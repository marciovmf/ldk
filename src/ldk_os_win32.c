#include <ldk.h>
#include <ldk_os.h>
#include "ldk_geom.h"
#include "ldk_gl.h"

#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <stdx/stdx_string.h>
#include <stdx/stdx_filesystem.h>
#include <stdx/stdx_log.h>

#ifdef LDK_DEBUG
#include <DbgHelp.h>
#endif

#ifndef LDK_WIN32_MAX_EVENTS
#define LDK_WIN32_MAX_EVENTS 64
#endif

#ifndef LDK_WIN32_MAX_WINDOWS
#define LDK_WIN32_MAX_WINDOWS 64
#endif

#ifndef LDK_WIN32_STACK_TRACE_SIZE_MAX
#define LDK_WIN32_STACK_TRACE_SIZE_MAX 64
#endif

// ---------------------------------------------------------------------------
// Extern
// ---------------------------------------------------------------------------

extern void *ldk_win32_opengl_proc_address_get(char *name);
extern void ldk_opengl_function_pointers_get();

// XInput specifics
typedef struct _XINPUT_GAMEPAD
{
  WORD wButtons;
  BYTE bLeftTrigger;
  BYTE bRightTrigger;
  SHORT sThumbLX;
  SHORT sThumbLY;
  SHORT sThumbRX;
  SHORT sThumbRY;
} XINPUT_GAMEPAD, *PXINPUT_GAMEPAD;

typedef struct _XINPUT_STATE
{
  DWORD dwPacketNumber;
  XINPUT_GAMEPAD Gamepad;
} XINPUT_STATE, *PXINPUT_STATE;

typedef struct _XINPUT_VIBRATION
{
  WORD wLeftMotorSpeed;
  WORD wRightMotorSpeed;
} XINPUT_VIBRATION, *PXINPUT_VIBRATION;

#define XINPUT_GAMEPAD_DPAD_UP 0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN 0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT 0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x0008
#define XINPUT_GAMEPAD_START 0x0010
#define XINPUT_GAMEPAD_BACK 0x0020
#define XINPUT_GAMEPAD_LEFT_THUMB 0x0040
#define XINPUT_GAMEPAD_RIGHT_THUMB 0x0080
#define XINPUT_GAMEPAD_LEFT_SHOULDER 0x0100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x0200
#define XINPUT_GAMEPAD_A 0x1000
#define XINPUT_GAMEPAD_B 0x2000
#define XINPUT_GAMEPAD_X 0x4000
#define XINPUT_GAMEPAD_Y 0x8000
// #define XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE  7849
#define XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE 9000
#define XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE 8689
#define XINPUT_GAMEPAD_TRIGGER_THRESHOLD 30
#define XINPUT_MAX_AXIS_VALUE 32767
#define XINPUT_MIN_AXIS_VALUE -32768
#define XINPUT_MAX_TRIGGER_VALUE 255

typedef DWORD (*XInputGetStateFunc)(DWORD dwUserIndex, XINPUT_STATE *pState);
typedef DWORD (*XInputSetStateFunc)(
    DWORD dwUserIndex, XINPUT_VIBRATION *pVibration);

// ---------------------------------------------------------------------------
// Internal
// ---------------------------------------------------------------------------

typedef struct
{
  bool close_flag;
  bool is_fullscreen;
  bool custom_titlebar;
  LDKWindowFlags
      activation_flags; // if window is created hidden, set this on show
  HWND handle;
  HDC dc;
  LONG_PTR prev_style;
  WINDOWPLACEMENT prev_placement;
  LDKRect drag_rect;
} LDKWin32Window;

typedef struct
{
  PFNWGLCHOOSEPIXELFORMATARBPROC wglChoosePixelFormatARB;
  PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB;
  PFNWGLSWAPINTERVALEXTPROC wglSwapIntervalEXT;
  PFNWGLGETSWAPINTERVALEXTPROC wglGetSwapIntervalEXT;
  HGLRC rc;
  u32 version_major;
  u32 version_minor;
  i32 pixel_format_attribs[16];
  i32 context_attribs[16];
  bool vsync;
} LDKWin32OpenGLAPI;

typedef enum
{
  WIN32_GRAPHICS_API_NONE = 0,
  WIN32_GRAPHICS_API_OPENGL = 1,
  WIN32_GRAPHICS_API_OPENGLES = 2,
  /* Expand this enum as we support other APIS */
} Win32GraphicsAPI;

static struct
{
  Win32GraphicsAPI api;
  union
  {
    LDKWin32OpenGLAPI gl;
  };
} s_graphicsAPIInfo = {0};

static struct
{
  LARGE_INTEGER frequency;
  LDKCursorType cursor_type;
  HWND mouse_capture_window;
  const void *mouse_capture_owner;
  LDKPoint mouse_capture_client_center;
  POINT mouse_capture_center;
  POINT mouse_capture_previous;

  // input state
  LDKKeyboardState keyboard_state;
  LDKMouseState mouse_state;
  LDKJoystickState joystick_state[LDK_JOYSTICK_MAX];

  // Event queue
  LDKEvent events[LDK_WIN32_MAX_EVENTS];
  u32 events_count;
  u32 events_poll_index;

  // All windows
  LDKWindow all_windows[LDK_WIN32_MAX_WINDOWS];
  LDKWindow all_hwnd[LDK_WIN32_MAX_WINDOWS];
  u32 windowCount;

  HCURSOR default_cursor;
  XInputGetStateFunc xinput_get_state;
  XInputSetStateFunc xinput_set_state;
} s_oswin32 = {0};

static char s_legacy_mouse_capture_owner;
static void s_mouse_capture_end(void);

static LRESULT s_window_proc(
    HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

DWORD s_xinput_get_state_stub(DWORD dwUserIndex, XINPUT_STATE *pState)
{
  ldk_log_error("No XInput ...");
  return ERROR_DEVICE_NOT_CONNECTED;
}

DWORD s_xinput_set_state_stub(DWORD dwUserIndex, XINPUT_VIBRATION *pVibration)
{
  ldk_log_error("No XInput ...");
  return ERROR_DEVICE_NOT_CONNECTED;
}

static bool s_xinput_init(void)
{
  memset(&s_oswin32.joystick_state, 0, sizeof(s_oswin32.joystick_state));

  char *xInputDllName = "xinput1_1.dll";
  HMODULE hXInput = LoadLibraryA(xInputDllName);
  if (!hXInput)
  {
    xInputDllName = "xinput9_1_0.dll";
    hXInput = LoadLibraryA(xInputDllName);
  }

  if (!hXInput)
  {
    xInputDllName = "xinput1_3.dll";
    hXInput = LoadLibraryA(xInputDllName);
  }

  if (!hXInput)
  {
    ldk_log_error("could not initialize xinput. No valid xinput dll found");
    s_oswin32.xinput_get_state = (XInputGetStateFunc)s_xinput_get_state_stub;
    s_oswin32.xinput_set_state = (XInputSetStateFunc)s_xinput_set_state_stub;
    return false;
  }

  // get xinput function pointers
  s_oswin32.xinput_get_state =
      (XInputGetStateFunc)GetProcAddress(hXInput, "XInputGetState");
  s_oswin32.xinput_set_state =
      (XInputSetStateFunc)GetProcAddress(hXInput, "XInputSetState");

  if (!s_oswin32.xinput_get_state)
    s_oswin32.xinput_get_state = (XInputGetStateFunc)s_xinput_get_state_stub;

  if (!s_oswin32.xinput_set_state)
    s_oswin32.xinput_set_state = (XInputSetStateFunc)s_xinput_set_state_stub;
  return true;
}

static inline void s_xinput_poll_events(void)
{
  // get gamepad input
  for (i32 gamepadIndex = 0; gamepadIndex < LDK_JOYSTICK_MAX; gamepadIndex++)
  {
    XINPUT_STATE xinputState = {0};
    LDKJoystickState *joystick_state = &s_oswin32.joystick_state[gamepadIndex];

    // ignore unconnected controllers
    if (s_oswin32.xinput_get_state(gamepadIndex, &xinputState) !=
        ERROR_SUCCESS)
    {
      memset(joystick_state, 0, sizeof(*joystick_state));
      continue;
    }

    // digital buttons
    WORD buttons = xinputState.Gamepad.wButtons;
    u8 isDown = 0;
    u8 wasDown = 0;

    const u32 pressedBit = LDK_JOYSTICK_PRESSED_BIT;

    // Buttons
    isDown = (buttons & XINPUT_GAMEPAD_DPAD_UP) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_UP] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_UP] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_DPAD_DOWN) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_DOWN] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_DOWN] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_LEFT] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_LEFT] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_RIGHT] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_DPAD_RIGHT] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_START) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_START] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_START] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_BACK) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_BACK] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_BACK] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_LEFT_THUMB) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_LEFT_THUMB] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_LEFT_THUMB] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_RIGHT_THUMB] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_RIGHT_THUMB] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_LEFT_SHOULDER] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_LEFT_SHOULDER] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) > 0;
    wasDown =
        joystick_state->button[LDK_JOYSTICK_BUTTON_RIGHT_SHOULDER] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_RIGHT_SHOULDER] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_A) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_A] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_A] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_B) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_B] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_B] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_X) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_X] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_X] =
        ((isDown ^ wasDown) << 1) | isDown;

    isDown = (buttons & XINPUT_GAMEPAD_Y) > 0;
    wasDown = joystick_state->button[LDK_JOYSTICK_BUTTON_Y] & pressedBit;
    joystick_state->button[LDK_JOYSTICK_BUTTON_Y] =
        ((isDown ^ wasDown) << 1) | isDown;

#define GAMEPAD_AXIS_VALUE(value)                                              \
  (value /                                                                     \
      (float)(value < 0 ? XINPUT_MIN_AXIS_VALUE * -1 : XINPUT_MAX_AXIS_VALUE))
#define GAMEPAD_AXIS_IS_DEADZONE(value, deadzone)                              \
  (value > -deadzone && value < deadzone)

    // Left thumb axis
    i32 axisX = xinputState.Gamepad.sThumbLX;
    i32 axisY = xinputState.Gamepad.sThumbLY;
    i32 deadZone = XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE;

    // TODO(marcio): Implement deadZone filtering correctly. This is not enough!
    joystick_state->axis[LDK_JOYSTICK_AXIS_LX] =
        GAMEPAD_AXIS_IS_DEADZONE(axisX, deadZone) ? 0.0f
                                                  : GAMEPAD_AXIS_VALUE(axisX);

    joystick_state->axis[LDK_JOYSTICK_AXIS_LY] =
        GAMEPAD_AXIS_IS_DEADZONE(axisY, deadZone) ? 0.0f
                                                  : GAMEPAD_AXIS_VALUE(axisY);

    // Right thumb axis
    axisX = xinputState.Gamepad.sThumbRX;
    axisY = xinputState.Gamepad.sThumbRY;
    deadZone = XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;

    joystick_state->axis[LDK_JOYSTICK_AXIS_RX] =
        GAMEPAD_AXIS_IS_DEADZONE(axisX, deadZone) ? 0.0f
                                                  : GAMEPAD_AXIS_VALUE(axisX);

    joystick_state->axis[LDK_JOYSTICK_AXIS_RY] =
        GAMEPAD_AXIS_IS_DEADZONE(axisY, deadZone) ? 0.0f
                                                  : GAMEPAD_AXIS_VALUE(axisY);

    // Left trigger
    axisX = xinputState.Gamepad.bLeftTrigger;
    axisY = xinputState.Gamepad.bRightTrigger;
    deadZone = XINPUT_GAMEPAD_TRIGGER_THRESHOLD;

    joystick_state->axis[LDK_JOYSTICK_AXIS_LTRIGGER] =
        GAMEPAD_AXIS_IS_DEADZONE(axisX, deadZone)
            ? 0.0f
            : axisX / (float)XINPUT_MAX_TRIGGER_VALUE;

    joystick_state->axis[LDK_JOYSTICK_AXIS_RTRIGGER] =
        GAMEPAD_AXIS_IS_DEADZONE(axisY, deadZone)
            ? 0.0f
            : axisY / (float)XINPUT_MAX_TRIGGER_VALUE;

#undef GAMEPAD_AXIS_IS_DEADZONE
#undef GAMEPAD_AXIS_VALUE

    joystick_state->connected = true;
  }
}

inline static bool s_graphics_api_is_opengl(Win32GraphicsAPI api)
{
  return (
      api == WIN32_GRAPHICS_API_OPENGL || api == WIN32_GRAPHICS_API_OPENGLES);
}

static bool s_opengl_vsync_apply(void)
{
  if (!s_graphics_api_is_opengl(s_graphicsAPIInfo.api) ||
      !s_graphicsAPIInfo.gl.wglSwapIntervalEXT)
  {
    return false;
  }

  return s_graphicsAPIInfo.gl.wglSwapIntervalEXT(s_graphicsAPIInfo.gl.vsync);
}

static LDKEvent *s_win32_event_new(void)
{
  if (s_oswin32.events_count >= LDK_WIN32_MAX_EVENTS)
  {
    ldk_log_error(
        "Reached the maximum number of OS events %d.", LDK_WIN32_MAX_EVENTS);
    return NULL;
  }

  LDKEvent *eventPtr = &(s_oswin32.events[s_oswin32.events_count++]);
  return eventPtr;
}

inline static bool s_opengl_init(Win32GraphicsAPI api, i32 glVersionMajor,
    i32 glVersionMinor, i32 color_bits, i32 depth_bits)
{
  LDKWin32Window *dummyWindow = ldk_os_window_create("", 0, 0);
  bool isGLES = api == WIN32_GRAPHICS_API_OPENGLES;

  PIXELFORMATDESCRIPTOR pfd = {
      sizeof(PIXELFORMATDESCRIPTOR), //  size of this pfd
      1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
      PFD_TYPE_RGBA, (BYTE)depth_bits, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      (BYTE)color_bits, 0, 0, PFD_MAIN_PLANE, 0, 0, 0, 0};

  int pixelFormat = ChoosePixelFormat(dummyWindow->dc, &pfd);
  if (!pixelFormat)
  {
    ldk_log_error("Unable to allocate a pixel format");
    ldk_os_window_destroy(dummyWindow);
    return false;
  }

  if (!SetPixelFormat(dummyWindow->dc, pixelFormat, &pfd))
  {
    ldk_log_error("Unable to set a pixel format");
    ldk_os_window_destroy(dummyWindow);
    return false;
  }

  HGLRC rc = s_graphicsAPIInfo.gl.rc;
  if (!rc)
  {
    rc = wglCreateContext(dummyWindow->dc);
    if (!rc)
    {
      ldk_log_error("Unable to create a valid OpenGL context");
      ldk_os_window_destroy(dummyWindow);
      return false;
    }
  }

  if (!wglMakeCurrent(dummyWindow->dc, rc))
  {
    ldk_log_error("Unable to set OpenGL context current");
    ldk_os_window_destroy(dummyWindow);
    return false;
  }

  const int pixel_format_attrib_list[] = {WGL_DRAW_TO_WINDOW_ARB, GL_TRUE,
      WGL_SUPPORT_OPENGL_ARB, GL_TRUE, WGL_DOUBLE_BUFFER_ARB, GL_TRUE,
      WGL_COLOR_BITS_ARB, color_bits, WGL_DEPTH_BITS_ARB, depth_bits,
      // WGL_STENCIL_BITS_ARB, 8,

      // uncomment for sRGB framebuffer, from WGL_ARB_framebuffer_SRGB extension
      // https://www.khronos.org/registry/OpenGL/extensions/ARB/ARB_framebuffer_SRGB.txt
      // WGL_FRAMEBUFFER_SRGB_CAPABLE_ARB,  GL_TRUE,
      // uncomment for multisampeld framebuffer, from WGL_ARB_multisample
      // extension
      // https://www.khronos.org/registry/OpenGL/extensions/ARB/ARB_multisample.txt
      WGL_SAMPLE_BUFFERS_ARB, 1, WGL_SAMPLES_ARB, 4, // 4x MSAA
      0};

  const int context_attribs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, glVersionMajor,
      WGL_CONTEXT_MINOR_VERSION_ARB, glVersionMinor, WGL_CONTEXT_FLAGS_ARB,
#ifdef LDK_DEBUG
      WGL_CONTEXT_DEBUG_BIT_ARB |
#endif
          (isGLES ? WGL_CONTEXT_ES_PROFILE_BIT_EXT
                  : WGL_CONTEXT_CORE_PROFILE_BIT_ARB),
      0};

  // Initialize the global rendering api info with OpenGL api details
  s_graphicsAPIInfo.api = api;
  s_graphicsAPIInfo.gl.rc = 0;
  s_graphicsAPIInfo.gl.version_major = glVersionMajor;
  s_graphicsAPIInfo.gl.version_minor = glVersionMinor;
  s_graphicsAPIInfo.gl.wglChoosePixelFormatARB =
      (PFNWGLCHOOSEPIXELFORMATARBPROC)wglGetProcAddress(
          "wglChoosePixelFormatARB");
  s_graphicsAPIInfo.gl.wglCreateContextAttribsARB =
      (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress(
          "wglCreateContextAttribsARB");
  s_graphicsAPIInfo.gl.wglSwapIntervalEXT =
      (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT");
  s_graphicsAPIInfo.gl.wglGetSwapIntervalEXT =
      (PFNWGLGETSWAPINTERVALEXTPROC)wglGetProcAddress("wglGetSwapIntervalEXT");
  s_graphicsAPIInfo.gl.vsync = true;

  memcpy(s_graphicsAPIInfo.gl.pixel_format_attribs, pixel_format_attrib_list,
      sizeof(pixel_format_attrib_list));
  memcpy(s_graphicsAPIInfo.gl.context_attribs, context_attribs,
      sizeof(context_attribs));

  // Get function pointers
  ldk_opengl_function_pointers_get();

  wglMakeCurrent(0, 0);
  wglDeleteContext(rc);
  ldk_os_window_destroy(dummyWindow);
  return true;
}

inline static LDKWindow s_ldkwindow_from_win32_hwnd(HWND hWnd)
{
  for (u32 i = 0; i < s_oswin32.windowCount; i++)
  {
    if (s_oswin32.all_hwnd[i] == hWnd)
      return s_oswin32.all_windows[i];
  }

  return NULL;
}

static u8 s_win32_keyboard_physical_key_state(i32 vk_code)
{
  return (GetAsyncKeyState(vk_code) & 0x8000)
      ? LDK_KEYBOARD_PRESSED_BIT
      : 0;
}

static void s_win32_keyboard_modifiers_sync(void)
{
  u8 left_control = s_win32_keyboard_physical_key_state(VK_LCONTROL);
  u8 right_control = s_win32_keyboard_physical_key_state(VK_RCONTROL);
  u8 left_shift = s_win32_keyboard_physical_key_state(VK_LSHIFT);
  u8 right_shift = s_win32_keyboard_physical_key_state(VK_RSHIFT);
  u8 left_alt = s_win32_keyboard_physical_key_state(VK_LMENU);
  u8 right_alt = s_win32_keyboard_physical_key_state(VK_RMENU);

  s_oswin32.keyboard_state.key[VK_LCONTROL] = left_control;
  s_oswin32.keyboard_state.key[VK_RCONTROL] = right_control;
  s_oswin32.keyboard_state.key[VK_CONTROL] = left_control | right_control;

  s_oswin32.keyboard_state.key[VK_LSHIFT] = left_shift;
  s_oswin32.keyboard_state.key[VK_RSHIFT] = right_shift;
  s_oswin32.keyboard_state.key[VK_SHIFT] = left_shift | right_shift;

  s_oswin32.keyboard_state.key[VK_LMENU] = left_alt;
  s_oswin32.keyboard_state.key[VK_RMENU] = right_alt;
  s_oswin32.keyboard_state.key[VK_MENU] = left_alt | right_alt;
}

/*
 * Mouse button state keeps the public PRESSED and CHANGED bits, plus two
 * Win32-private bits for the individual press and release transitions.
 * Both transitions may arrive during one event pump when a frame stalls.
 */
#define LDK_WIN32_MOUSE_DOWN_THIS_FRAME_BIT (1u << 2)
#define LDK_WIN32_MOUSE_UP_THIS_FRAME_BIT (1u << 3)

static void s_win32_mouse_button_state_update(
    LDKMouseButton button, bool is_down)
{
  unsigned char *state = &s_oswin32.mouse_state.button[button];
  bool was_down = (*state & LDK_MOUSE_PRESSED_BIT) != 0;

  if (is_down == was_down)
  {
    return;
  }

  if (is_down)
  {
    *state |= LDK_MOUSE_PRESSED_BIT | LDK_MOUSE_CHANGED_THIS_FRAME_BIT |
              LDK_WIN32_MOUSE_DOWN_THIS_FRAME_BIT;
  }
  else
  {
    *state &= ~LDK_MOUSE_PRESSED_BIT;
    *state |= LDK_MOUSE_CHANGED_THIS_FRAME_BIT |
              LDK_WIN32_MOUSE_UP_THIS_FRAME_BIT;
  }
}

static void s_win32_input_state_clear(void)
{
  memset(&s_oswin32.keyboard_state, 0, sizeof(s_oswin32.keyboard_state));

  for (i32 button = 0; button < LDK_MOUSE_MAX_BUTTONS; button++)
  {
    s_oswin32.mouse_state.button[button] = 0;
  }

  s_oswin32.mouse_state.wheel_delta = 0;
  s_oswin32.mouse_state.cursor_relative.x = 0;
  s_oswin32.mouse_state.cursor_relative.y = 0;
}

// ---------------------------------------------------------------------------
// Initialization
// ---------------------------------------------------------------------------

bool ldk_os_initialize()
{
  s_win32_input_state_clear();
  QueryPerformanceFrequency(&s_oswin32.frequency);
  s_xinput_init();
  return true;
}

void ldk_os_terminate(void)
{
  s_mouse_capture_end();
}

void ldk_os_stack_trace_print(void)
{
#ifdef LDK_DEBUG
  static bool once = false;
  if (!once)
  {
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
    once = true;
  }

  const int max_stack_trace_size = LDK_WIN32_STACK_TRACE_SIZE_MAX;
  void *stack_trace[LDK_WIN32_STACK_TRACE_SIZE_MAX];
  USHORT frames =
      CaptureStackBackTrace(1, max_stack_trace_size, stack_trace, NULL);

  SYMBOL_INFO *symbol_info =
      (SYMBOL_INFO *)malloc(sizeof(SYMBOL_INFO) + 256 * sizeof(char));
  symbol_info->MaxNameLen = 255;
  symbol_info->SizeOfStruct = sizeof(SYMBOL_INFO);

  for (USHORT i = 0; i < frames; i++)
  {
    SymFromAddr(GetCurrentProcess(), (DWORD64)(stack_trace[i]), 0, symbol_info);

    IMAGEHLP_LINE64 line_info;
    line_info.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
    DWORD displacement;
    SymGetLineFromAddr64(GetCurrentProcess(), (DWORD64)(stack_trace[i]),
        &displacement, &line_info);

#ifdef LDK_COMPILER_MSVC
    if (x_cstr_ends_with(symbol_info->Name, "s_on_signal") ||
        x_cstr_ends_with(symbol_info->Name, "seh_filter_exe"))
      continue;

    if (line_info.FileName &&
        (x_cstr_ends_with(
             line_info.FileName, "vcstartup\\src\\startup\\exe_common.inl") ||
            x_cstr_ends_with(line_info.FileName,
                "src\\vctools\\crt\\vcstartup\\src\\startup\\exe_main.cpp") ||
            x_cstr_ends_with(line_info.FileName,
                "vctools\\crt\\vcstartup\\src\\rtc\\error.cpp") ||
            x_cstr_ends_with(line_info.FileName,
                "vctools\\crt\\vcstartup\\src\\rtc\\stack.cpp")))
    {
      continue;
    }
#endif
    // Print the stack trace information

    ldk_log_info("\tat %s(%s:%d)\n", symbol_info->Name,
        (line_info.FileName ? line_info.FileName : "N/A"),
        line_info.LineNumber);
  }

  free(symbol_info);
#endif
}

// ---------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------

void *ldk_os_memory_alloc(size_t size)
{
  void *mem = malloc(size);
  if (mem == NULL)
  {
    ldk_log_error("Memmory allocation failed");
    ldk_os_stack_trace_print();
  }
  return mem;
}

void ldk_os_memory_free(void *memory)
{
  free(memory);
}

void *ldk_os_memory_resize(void *memory, size_t size)
{
  void *mem = realloc(memory, size);
  if (mem == NULL)
  {
    ldk_log_error("Memmory allocation failed");
    ldk_os_stack_trace_print();
  }

  return mem;
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------

u64 ldk_os_time_ticks_get(void)
{
  LARGE_INTEGER counter;
  QueryPerformanceCounter(&counter);
  return counter.QuadPart;
}

double ldk_os_time_ticks_interval_get_seconds(u64 start, u64 end)
{
  return ((end - start) / (double)s_oswin32.frequency.QuadPart);
}

double ldk_os_time_ticks_interval_get_milliseconds(u64 start, u64 end)
{
  double difference = (end - start) * 1000.0;
  return (difference / s_oswin32.frequency.QuadPart);
}

double ldk_os_time_ticks_interval_get_nanoseconds(u64 start, u64 end)
{
  double difference = (end - start) * 1000000000.0;
  return (difference / s_oswin32.frequency.QuadPart);
}

// ---------------------------------------------------------------------------
// Windowing
// ---------------------------------------------------------------------------

void LDK_API ldk_os_graphics_context_destroy(LDKGCtx context)
{
  X_ASSERT(context == &s_graphicsAPIInfo);

  bool isOpenGL = s_graphics_api_is_opengl(s_graphicsAPIInfo.api);
  if (isOpenGL)
  {
    wglDeleteContext(s_graphicsAPIInfo.gl.rc);
    s_graphicsAPIInfo.api = WIN32_GRAPHICS_API_NONE;
  }
}

void ldk_os_window_destroy(LDKWindow window)
{
  if (window && ((LDKWin32Window *)window)->handle ==
                    s_oswin32.mouse_capture_window)
  {
    s_mouse_capture_end();
  }
  u32 lastWindowIndex = s_oswin32.windowCount - 1;
  for (u32 i = 0; i < s_oswin32.windowCount; i++)
  {
    if (s_oswin32.all_windows[i] == window)
    {
      if (i != lastWindowIndex)
      {
        s_oswin32.all_windows[i] = s_oswin32.all_windows[lastWindowIndex];
        s_oswin32.all_hwnd[i] = s_oswin32.all_hwnd[lastWindowIndex];
      }

      s_oswin32.all_windows[lastWindowIndex] = NULL;
      s_oswin32.all_hwnd[lastWindowIndex] = NULL;
      s_oswin32.windowCount--;
      break;
    }
  }

  LDKWin32Window *ldk_window = ((LDKWin32Window *)window);
  DeleteDC(ldk_window->dc);
  DestroyWindow(ldk_window->handle);
  ldk_os_memory_free(window);
}

LDKWindow ldk_os_window_create_with_flags(
    const char *title, i32 width, i32 height, LDKWindowFlags flags)
{
  if (s_oswin32.windowCount > LDK_WIN32_MAX_WINDOWS)
  {
    ldk_log_error(
        "Exceeded maximum number of windows %d", LDK_WIN32_MAX_WINDOWS);
    return NULL;
  }

  const char *ldk_window_class = "LDK_WINDOW_CLASS";
  HINSTANCE hInstance = GetModuleHandleA(NULL);
  WNDCLASSEXA wc = {0};

  // const DWORD style_bare = WS_POPUP  | WS_SIZEBOX | WS_THICKFRAME;
  const DWORD style_bare = WS_POPUP;
  const DWORD style_default = WS_OVERLAPPEDWINDOW;
  DWORD windowStyle =
      (flags & LDK_WINDOW_FLAG_NOTITLEBAR) ? style_bare : style_default;

  // Calculate total window size
  RECT clientArea = {(LONG)0, (LONG)0, (LONG)width, (LONG)height};
  if (!AdjustWindowRect(&clientArea, windowStyle, FALSE))
  {
    ldk_log_error("Could not calculate window size", 0);
  }

  if (!GetClassInfoExA(hInstance, ldk_window_class, &wc))
  {
    wc.cbSize = sizeof(WNDCLASSEXA);
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = (WNDPROC)&s_window_proc;
    wc.hInstance = hInstance;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = ldk_window_class;

    // Do not try registering the class multiple times
    if (!RegisterClassExA(&wc))
    {
      ldk_log_error("Could not register window class", 0);
      return NULL;
    }
  }

  if (flags & LDK_WINDOW_FLAG_NORESIZE)
    windowStyle &= ~WS_SIZEBOX;

  u32 windowWidth = clientArea.right - clientArea.left;
  u32 windowHeight = clientArea.bottom - clientArea.top;
  u32 position_x = CW_USEDEFAULT;
  u32 position_y = CW_USEDEFAULT;

  if (flags * LDK_WINDOW_FLAG_CENTERED)
  {
    RECT desktop_rect;
    GetClientRect(GetDesktopWindow(), &desktop_rect);
    position_x = desktop_rect.right / 2 - width / 2;
    position_y = desktop_rect.bottom / 2 - height / 2;
  }

  HWND window_handle =
      CreateWindowExA(0, ldk_window_class, title, windowStyle, position_x,
          position_y, windowWidth, windowHeight, NULL, NULL, hInstance, NULL);

  if (!window_handle)
  {
    ldk_log_error("Could not create a window", 0);
    return NULL;
  }

  DWORD showFlag = (flags & LDK_WINDOW_FLAG_NORMAL) ? SW_SHOWNORMAL : 0;
  showFlag |= (flags & LDK_WINDOW_FLAG_MINIMIZED) ? SW_SHOWMINIMIZED : 0;
  showFlag |= (flags & LDK_WINDOW_FLAG_MAXIMIZED) ? SW_SHOWMAXIMIZED : 0;

  if (!(flags & LDK_WINDOW_FLAG_HIDDEN))
    ShowWindow(window_handle, showFlag);

  LDKWin32Window *window = ldk_os_memory_alloc(sizeof(LDKWin32Window));
  window->handle = window_handle;
  window->dc = GetDC(window_handle);
  window->is_fullscreen = false;
  window->custom_titlebar = false;
  window->close_flag = false;
  window->drag_rect = ldk_rect(0, 0, windowWidth, windowHeight);
  window->activation_flags = flags;

  bool isOpenGL = s_graphics_api_is_opengl(s_graphicsAPIInfo.api);
  if (isOpenGL)
  {
    int pixelFormat;
    int num_pixel_formats = 0;
    PIXELFORMATDESCRIPTOR pfd;

    const int *pixel_format_attrib_list =
        (const int *)s_graphicsAPIInfo.gl.pixel_format_attribs;
    const int *context_attrib_list =
        (const int *)s_graphicsAPIInfo.gl.context_attribs;

    s_graphicsAPIInfo.gl.wglChoosePixelFormatARB(window->dc,
        pixel_format_attrib_list, NULL, 1, &pixelFormat,
        (UINT *)&num_pixel_formats);

    if (num_pixel_formats <= 0)
    {
      ldk_log_error("Unable to get a valid pixel format", 0);
      return NULL;
    }

    if (!SetPixelFormat(window->dc, pixelFormat, &pfd))
    {
      ldk_log_error("Unable to set a pixel format", 0);
      return NULL;
    }

    HGLRC rc = s_graphicsAPIInfo.gl.rc;

    if (!rc)
    {
      rc = s_graphicsAPIInfo.gl.wglCreateContextAttribsARB(
          window->dc, NULL, context_attrib_list);

      if (!rc)
      {
        return NULL;
      }

      s_graphicsAPIInfo.gl.rc = rc;
    }

    if (!wglMakeCurrent(window->dc, rc))
    {
      ldk_log_error("Unable to set OpenGL context current", 0);
      return NULL;
    }

    s_opengl_vsync_apply();
  }

  if (s_oswin32.default_cursor == 0)
    s_oswin32.default_cursor = LoadCursor(NULL, IDC_ARROW);

  SetCursor(s_oswin32.default_cursor);
  u32 windowIndex = s_oswin32.windowCount++;
  s_oswin32.all_windows[windowIndex] = window;
  s_oswin32.all_hwnd[windowIndex] = window->handle;
  return window;
}

LDKWindow ldk_os_window_create(const char *title, i32 width, i32 height)
{
  LDKWindowFlags defaultFlags = LDK_WINDOW_FLAG_NORMAL;
  return ldk_os_window_create_with_flags(title, width, height, defaultFlags);
}

bool ldk_os_window_should_close(LDKWindow window)
{
  return ((LDKWin32Window *)window)->close_flag;
}

void ldk_os_events_pump(void)
{
  MSG msg;

  // Do not invalidate events that have not been consumed yet.
  if (s_oswin32.events_poll_index < s_oswin32.events_count)
  {
    return;
  }

  s_oswin32.events_count = 0;
  s_oswin32.events_poll_index = 0;

  // clean up changed bit for keyboard keys
  for (int keyCode = 0; keyCode < LDK_KEYBOARD_MAX_KEYS; keyCode++)
  {
    s_oswin32.keyboard_state.key[keyCode] &=
        ~LDK_KEYBOARD_CHANGED_THIS_FRAME_BIT;
  }

  // Clear all mouse transition bits, keeping only the held-button state.
  for (int button = 0; button < LDK_MOUSE_MAX_BUTTONS; button++)
  {
    s_oswin32.mouse_state.button[button] &= LDK_MOUSE_PRESSED_BIT;
  }

  // reset wheel delta
  s_oswin32.mouse_state.wheel_delta = 0;
  s_oswin32.mouse_state.cursor_relative.x = 0;
  s_oswin32.mouse_state.cursor_relative.y = 0;

  // Modifier key-up messages can be lost while focus changes (for example
  // when launching the application with Ctrl+F5). Reconcile the persistent
  // state with the physical keyboard before processing this frame's events.
  s_win32_keyboard_modifiers_sync();

  while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
  {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }

  // clean up changed bit for joystick buttons
  for (u32 joystickId = 0; joystickId < LDK_JOYSTICK_MAX; joystickId++)
  {
    for (int button = 0; button < LDK_JOYSTICK_NUM_BUTTONS; button++)
    {
      s_oswin32.joystick_state[joystickId].button[button] &=
          ~LDK_JOYSTICK_CHANGED_THIS_FRAME_BIT;
    }
  }

  s_xinput_poll_events();
}

bool ldk_os_event_next(LDKEvent *event)
{
  X_ASSERT(event != NULL);

  if (s_oswin32.events_poll_index < s_oswin32.events_count)
  {
    memcpy(event, &s_oswin32.events[s_oswin32.events_poll_index++],
        sizeof(LDKEvent));
    return true;
  }

  s_oswin32.events_count = 0;
  s_oswin32.events_poll_index = 0;
  event->type = LDK_EVENT_TYPE_NONE;
  return false;
}

bool ldk_os_events_poll(LDKEvent *event)
{
  // Backwards-compatible convenience API. A complete while(poll()) loop pumps
  // the OS once and then only drains the queued events.
  if (s_oswin32.events_count == 0 && s_oswin32.events_poll_index == 0)
  {
    ldk_os_events_pump();
  }

  return ldk_os_event_next(event);
}

void ldk_os_window_buffers_swap(LDKWindow window)
{
  SwapBuffers(((LDKWin32Window *)window)->dc);
}

bool ldk_os_window_fullscreen_get(LDKWindow window)
{
  return ((LDKWin32Window *)window)->is_fullscreen;
}

bool s_win32_enter_exclusive_fullscreen(HWND hWnd)
{
  HMONITOR hMonitor;
  MONITORINFOEX monitorInfo;
  DEVMODE mode;
  LONG result;

  if (!hWnd)
  {
    return false;
  }

  hMonitor = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);

  ZeroMemory(&monitorInfo, sizeof(monitorInfo));
  monitorInfo.cbSize = sizeof(monitorInfo);

  if (!GetMonitorInfo(hMonitor, (MONITORINFO *)&monitorInfo))
  {
    return false;
  }

  ZeroMemory(&mode, sizeof(mode));
  mode.dmSize = sizeof(mode);

  if (!EnumDisplaySettings(monitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &mode))
  {
    return false;
  }

  result = ChangeDisplaySettingsEx(
      monitorInfo.szDevice, &mode, NULL, CDS_FULLSCREEN, NULL);

  if (result != DISP_CHANGE_SUCCESSFUL)
  {
    ldk_log_error(
        "Failed to change '%s' display settings\n", monitorInfo.szDevice);
    return false;
  }

  SetWindowLongPtr(hWnd, GWL_STYLE,
      GetWindowLongPtr(hWnd, GWL_STYLE) & ~(WS_CAPTION | WS_THICKFRAME));

  SetWindowPos(hWnd, HWND_TOP, mode.dmPosition.x, mode.dmPosition.y,
      mode.dmPelsWidth, mode.dmPelsHeight,
      SWP_NOOWNERZORDER | SWP_FRAMECHANGED);

  return true;
}

bool s_win32_exit_exclusive_fullscreen(HWND hWnd)
{
  HMONITOR hMonitor;
  MONITORINFOEX monitorInfo;
  LONG result;

  if (!hWnd)
  {
    return false;
  }

  hMonitor = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);

  ZeroMemory(&monitorInfo, sizeof(monitorInfo));
  monitorInfo.cbSize = sizeof(monitorInfo);

  if (!GetMonitorInfo(hMonitor, (MONITORINFO *)&monitorInfo))
  {
    result = ChangeDisplaySettingsEx(NULL, NULL, NULL, 0, NULL);
  }
  else
  {
    result = ChangeDisplaySettingsEx(monitorInfo.szDevice, NULL, NULL, 0, NULL);
  }

  if (result != DISP_CHANGE_SUCCESSFUL)
  {
    return false;
  }

  return true;
}

bool ldk_os_window_fullscreen_set(LDKWindow window, bool fs)
{
  LDKWin32Window *win32Window = (LDKWin32Window *)window;
  HWND hWnd = win32Window->handle;

  if (fs == win32Window->is_fullscreen)
  {
    return true;
  }

  if (fs)
  {
    win32Window->prev_style = GetWindowLongPtr(hWnd, GWL_STYLE);

    win32Window->prev_placement.length = sizeof(WINDOWPLACEMENT);
    if (!GetWindowPlacement(hWnd, &win32Window->prev_placement))
    {
      return false;
    }

    if (!s_win32_enter_exclusive_fullscreen(hWnd))
    {
      return false;
    }

    win32Window->is_fullscreen = true;
    return true;
  }

  if (!s_win32_exit_exclusive_fullscreen(hWnd))
  {
    return false;
  }

  SetWindowLongPtr(hWnd, GWL_STYLE, win32Window->prev_style);

  win32Window->prev_placement.length = sizeof(WINDOWPLACEMENT);
  SetWindowPlacement(hWnd, &win32Window->prev_placement);

  SetWindowPos(hWnd, NULL, 0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
          SWP_FRAMECHANGED);

  ShowWindow(hWnd, SW_RESTORE);

  win32Window->is_fullscreen = false;
  return true;
}

LDKSize ldk_os_window_client_area_size_get(LDKWindow window)
{
  HWND handle = ((LDKWin32Window *)window)->handle;
  RECT rect;
  GetClientRect(handle, &rect);
  LDKSize size = {.w = rect.right, .h = rect.bottom};
  return size;
}

LDKPoint ldk_os_window_position_get(LDKWindow window)
{
  HWND handle = ((LDKWin32Window *)window)->handle;
  RECT rect;
  GetClientRect(handle, &rect);
  LDKPoint position = {.x = rect.right, .y = rect.bottom};
  return position;
}

void ldk_os_window_position_set(LDKWindow window, i32 x, i32 y)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  SetWindowPos(window_handle, NULL, x, y, 0, 0, SWP_NOSIZE);
}

void ldk_os_window_size_set(LDKWindow window, i32 width, i32 height)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  SetWindowPos(window_handle, NULL, 0, 0, width, height, SWP_NOMOVE);
}

LDKSize ldk_os_window_size_get(LDKWindow window)
{
  RECT rect;
  HWND handle = ((LDKWin32Window *)window)->handle;
  GetWindowRect(handle, &rect);
  LDKSize size = {rect.right - rect.left, rect.bottom - rect.top};
  return size;
}

void ldk_os_window_client_area_size_set(LDKWindow window, i32 width, i32 height)
{
  LDKWin32Window *w = (LDKWin32Window *)window;
  RECT clientArea = {(LONG)0, (LONG)0, (LONG)width, (LONG)height};
  bool custom_frame = w->custom_titlebar && !w->is_fullscreen;
  DWORD style = custom_frame
      ? (DWORD)GetWindowLongPtr(w->handle, GWL_STYLE)
      : WS_OVERLAPPEDWINDOW;
  if (!AdjustWindowRect(&clientArea, style, FALSE))
    return;

  // Match WM_NCCALCSIZE: only the side and bottom borders remain
  // outside the client area of a custom titlebar window.
  if (custom_frame)
    clientArea.top = 0;

  u32 windowWidth = clientArea.right - clientArea.left;
  u32 windowHeight = clientArea.bottom - clientArea.top;
  ldk_os_window_size_set(window, windowWidth, windowHeight);
}

void ldk_os_window_title_set(LDKWindow window, const char *title)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  SetWindowTextA(window_handle, title);
}

size_t ldk_os_window_title_get(LDKWindow window, XSmallstr *outTitle)
{
  if (!window || !outTitle)
    return 0;

  HWND window_handle = ((LDKWin32Window *)window)->handle;
  size_t length = (size_t)GetWindowTextLengthA(window_handle);
  outTitle->buf[0] = '\0';
  outTitle->length = 0;

  if (length >= sizeof(outTitle->buf))
    return length;

  outTitle->length = (size_t)GetWindowTextA(window_handle, outTitle->buf,
      (int)sizeof(outTitle->buf));
  return 0;
}

bool ldk_os_window_titlebar_set(LDKWindow window, bool visible)
{
  LDKWin32Window *w = (LDKWin32Window *)window;
  if (!w || w->is_fullscreen)
    return false;

  bool has_titlebar =
      (w->activation_flags & LDK_WINDOW_FLAG_NOTITLEBAR) == 0;
  if (has_titlebar == visible)
    return true;

  const LDKWindowFlags previous_flags = w->activation_flags;
  const bool previous_custom_titlebar = w->custom_titlebar;
  const LDKRect previous_drag_rect = w->drag_rect;
  const LONG_PTR previous_style = GetWindowLongPtr(w->handle, GWL_STYLE);
  LONG_PTR style = previous_style;

  if (visible)
  {
    // A window created with the legacy NOTITLEBAR flag uses WS_POPUP.
    // Restore a normal window style if its native titlebar is requested.
    if (!w->custom_titlebar)
    {
      style = (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW;
      if (w->activation_flags & LDK_WINDOW_FLAG_NORESIZE)
        style &= ~WS_THICKFRAME;
    }
    w->activation_flags &= ~LDK_WINDOW_FLAG_NOTITLEBAR;
    w->custom_titlebar = false;
  }
  else
  {
    // Keep the native window styles (system menu, resize and maximize).
    // WM_NCCALCSIZE removes the standard frame rather than WS_POPUP.
    w->activation_flags |= LDK_WINDOW_FLAG_NOTITLEBAR;
    w->custom_titlebar = true;
  }
  w->drag_rect = ldk_rect(0, 0, 0, 0);

  if (style != previous_style)
  {
    SetLastError(0);
    if (SetWindowLongPtr(w->handle, GWL_STYLE, style) == 0 &&
        GetLastError() != 0)
    {
      w->activation_flags = previous_flags;
      w->custom_titlebar = previous_custom_titlebar;
      w->drag_rect = previous_drag_rect;
      return false;
    }
  }

  const UINT flags = SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
      SWP_NOZORDER | SWP_NOACTIVATE;
  if (!SetWindowPos(w->handle, NULL, 0, 0, 0, 0, flags))
  {
    w->activation_flags = previous_flags;
    w->custom_titlebar = previous_custom_titlebar;
    w->drag_rect = previous_drag_rect;
    if (style != previous_style)
      SetWindowLongPtr(w->handle, GWL_STYLE, previous_style);
    SetWindowPos(w->handle, NULL, 0, 0, 0, 0, flags);
    return false;
  }

  return true;
}

bool ldk_os_window_icon_set(LDKWindow window, const char *iconPath)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  HICON hIcon = (HICON)LoadImage(
      NULL, iconPath, IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE);

  if (hIcon == NULL)
  {
    ldk_log_error("Failed to load icon '%s'", iconPath);
    return FALSE;
  }

  SendMessage(window_handle, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
  SendMessage(window_handle, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
  return TRUE;
}

bool ldk_os_window_show(LDKWindow window, bool show)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  return ShowWindow(window_handle, show ? SW_RESTORE : SW_HIDE);
}

void ldk_os_window_maximize(LDKWindow window)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  ShowWindow(window_handle, SW_SHOWMAXIMIZED);
}

bool ldk_os_window_is_maximized(LDKWindow window)
{
  return window && IsZoomed(((LDKWin32Window *)window)->handle);
}

void ldk_os_window_minimize(LDKWindow window)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  ShowWindow(window_handle, SW_SHOWMINIMIZED);
}

void ldk_os_window_restore(LDKWindow window)
{
  HWND window_handle = ((LDKWin32Window *)window)->handle;
  ShowWindow(window_handle, SW_RESTORE);
}

bool ldk_os_clipboard_text_set(LDKWindow window, const char *text)
{
  LDKWin32Window *ldk_window = (LDKWin32Window *)window;
  HGLOBAL memory;
  WCHAR *destination;
  int wide_length;

  if (!ldk_window || !text)
  {
    return false;
  }

  wide_length =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
  if (wide_length <= 0)
  {
    return false;
  }

  memory = GlobalAlloc(GMEM_MOVEABLE, (size_t)wide_length * sizeof(WCHAR));
  if (!memory)
  {
    return false;
  }

  destination = (WCHAR *)GlobalLock(memory);
  if (!destination)
  {
    GlobalFree(memory);
    return false;
  }

  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, destination,
          wide_length) <= 0)
  {
    GlobalUnlock(memory);
    GlobalFree(memory);
    return false;
  }

  GlobalUnlock(memory);

  if (!OpenClipboard(ldk_window->handle))
  {
    GlobalFree(memory);
    return false;
  }

  if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory))
  {
    GlobalFree(memory);
    CloseClipboard();
    return false;
  }

  CloseClipboard();
  return true;
}

size_t ldk_os_clipboard_text_get(
    LDKWindow window, char *out_text, size_t out_size)
{
  LDKWin32Window *ldk_window = (LDKWin32Window *)window;
  HANDLE memory;
  const WCHAR *source;
  int required_size;
  size_t text_length;

  if (out_text && out_size > 0)
  {
    out_text[0] = 0;
  }

  if (!ldk_window || !OpenClipboard(ldk_window->handle))
  {
    return 0;
  }

  memory = GetClipboardData(CF_UNICODETEXT);
  if (!memory)
  {
    CloseClipboard();
    return 0;
  }

  source = (const WCHAR *)GlobalLock(memory);
  if (!source)
  {
    CloseClipboard();
    return 0;
  }

  required_size = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, source, -1, NULL, 0, NULL, NULL);
  if (required_size <= 0)
  {
    GlobalUnlock(memory);
    CloseClipboard();
    return 0;
  }

  text_length = (size_t)required_size - 1;
  if (out_text && out_size >= (size_t)required_size)
  {
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source, -1, out_text,
            required_size, NULL, NULL) <= 0)
    {
      out_text[0] = 0;
      text_length = 0;
    }
  }

  GlobalUnlock(memory);
  CloseClipboard();
  return text_length;
}

void ldk_os_window_draggable_area_set(LDKWindow window, LDKRect rect)
{
  LDKWin32Window *w = (LDKWin32Window *)window;
  if (w && (w->activation_flags & LDK_WINDOW_FLAG_NOTITLEBAR))
    w->drag_rect = rect;
}

static LRESULT s_window_proc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
  bool is_mouse_button_down_event = false;
  i32 mouse_button_id = -1;
  LRESULT return_value = FALSE;

  LDKWin32Window *window = (LDKWin32Window *)s_ldkwindow_from_win32_hwnd(hwnd);

  switch (uMsg)
  {
  case WM_NCCALCSIZE:
  {
    // Exclusive fullscreen removes WS_CAPTION itself. Use the actual style
    // here because the fullscreen flag is updated after SetWindowPos.
    if (!window || !window->custom_titlebar ||
        !(GetWindowLongPtr(hwnd, GWL_STYLE) & WS_CAPTION))
      return DefWindowProc(hwnd, uMsg, wParam, lParam);

    RECT *client = wParam
        ? &((NCCALCSIZE_PARAMS *)lParam)->rgrc[0]
        : (RECT *)lParam;
    if (IsZoomed(hwnd))
    {
      // Maximized overlapped windows extend beyond the monitor work area.
      // Keep the custom client inside it, including on secondary monitors.
      MONITORINFO info = {0};
      info.cbSize = sizeof(info);
      HMONITOR monitor = MonitorFromRect(client, MONITOR_DEFAULTTONEAREST);
      RECT work_client;
      if (GetMonitorInfo(monitor, &info) &&
          IntersectRect(&work_client, client, &info.rcWork))
        *client = work_client;
    }
    else
    {
      // Retain the native side and bottom resize borders, but extend the
      // client area all the way to the top of the window. Leaving any
      // non-client area above it exposes a strip of the native titlebar.
      RECT proposed = *client;
      DefWindowProc(hwnd, uMsg, wParam, lParam);
      client->top = proposed.top;
      if (client->top > client->bottom)
        client->top = client->bottom;
    }
    return 0;
  }

  case WM_NCHITTEST:
  {
    if (!window || !(window->activation_flags & LDK_WINDOW_FLAG_NOTITLEBAR))
      return DefWindowProc(hwnd, uMsg, wParam, lParam);

    if (window->is_fullscreen ||
        (window->custom_titlebar &&
            !(GetWindowLongPtr(hwnd, GWL_STYLE) & WS_CAPTION)))
      return DefWindowProc(hwnd, uMsg, wParam, lParam);

    POINT p = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    RECT r;
    if (!ScreenToClient(hwnd, &p) || !GetClientRect(hwnd, &r))
      return DefWindowProc(hwnd, uMsg, wParam, lParam);

    bool inside_client = PtInRect(&r, p) != FALSE;
    if (!inside_client && !window->custom_titlebar)
      return DefWindowProc(hwnd, uMsg, wParam, lParam);

    // Keep client mouse interactions intact when they cross the titlebar.
    // The cached button state is set by WM_*BUTTONDOWN, not by hit testing.
    if (window->custom_titlebar &&
        (s_oswin32.mouse_capture_window == hwnd || GetCapture() == hwnd ||
            ldk_os_mouse_button_is_pressed(
                &s_oswin32.mouse_state, LDK_MOUSE_BUTTON_LEFT) ||
            ldk_os_mouse_button_is_pressed(
                &s_oswin32.mouse_state, LDK_MOUSE_BUTTON_RIGHT) ||
            ldk_os_mouse_button_is_pressed(
                &s_oswin32.mouse_state, LDK_MOUSE_BUTTON_MIDDLE) ||
            ldk_os_mouse_button_is_pressed(
                &s_oswin32.mouse_state, LDK_MOUSE_BUTTON_EXTRA_0) ||
            ldk_os_mouse_button_is_pressed(
                &s_oswin32.mouse_state, LDK_MOUSE_BUTTON_EXTRA_1)))
      return HTCLIENT;

    if (!IsZoomed(hwnd) &&
        !(window->activation_flags & LDK_WINDOW_FLAG_NORESIZE))
    {
      // The runtime custom frame retains the native side/bottom borders.
      // Reserve only a narrow client strip at the top for native resizing.
      // Legacy WS_POPUP windows retain their original inner resize borders.
      const int border_x = window->custom_titlebar ? 0 : 8;
      const int border_y = window->custom_titlebar ? 0 : 8;
      const int top_border = window->custom_titlebar ? 3 : border_y;
      bool left = p.x < r.left + border_x;
      bool right = p.x >= r.right - border_x;
      bool top = p.y < r.top + top_border;
      bool bottom = p.y >= r.bottom - border_y;

      if (top && left)
        return HTTOPLEFT;
      if (top && right)
        return HTTOPRIGHT;
      if (bottom && left)
        return HTBOTTOMLEFT;
      if (bottom && right)
        return HTBOTTOMRIGHT;
      if (left)
        return HTLEFT;
      if (right)
        return HTRIGHT;
      if (top)
        return HTTOP;
      if (bottom)
        return HTBOTTOM;
    }

    if (!inside_client)
      return HTBORDER;

    if (window->drag_rect.w > 0 && window->drag_rect.h > 0 &&
        ldk_rect_contains(&window->drag_rect, p.x, p.y))
      return HTCAPTION;

    return HTCLIENT;
  }

  case WM_NCMOUSEMOVE:
  {
    if (window && window->custom_titlebar && !window->is_fullscreen)
    {
      // The title is non-client for hit testing, but the editor still needs
      // the cursor position to clear its previous widget hover state.
      POINT p = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      if (ScreenToClient(hwnd, &p))
      {
        s_oswin32.mouse_state.cursor.x = p.x;
        s_oswin32.mouse_state.cursor.y = p.y;
      }
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
  }

  case WM_SETCURSOR:
  {
    if (LOWORD(lParam) == HTCLIENT)
    {
      ldk_os_cursor_type_set(s_oswin32.cursor_type);
      return TRUE;
    }

    return DefWindowProc(hwnd, uMsg, wParam, lParam);
  }
  break;

  case WM_ACTIVATE:
  {
    bool activate =
        (LOWORD(wParam) == WA_ACTIVE || LOWORD(wParam) == WA_CLICKACTIVE);

    if (activate)
    {
      s_win32_keyboard_modifiers_sync();
    }
    else
    {
      // Windows does not guarantee key/button release messages after focus is
      // lost. Clear persistent input state so modifiers and mouse buttons do
      // not remain stuck when the window becomes active again.
      if (hwnd == s_oswin32.mouse_capture_window)
      {
        s_mouse_capture_end();
      }
      s_win32_input_state_clear();
    }

    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_WINDOW;
    e->window_event.type =
        activate ? LDK_WINDOW_EVENT_ACTIVATE : LDK_WINDOW_EVENT_DEACTIVATE;
    e->window = window;
  }
  break;
  case WM_CHAR:
  {
    if (ldk_os_keyboard_key_is_pressed(
            &s_oswin32.keyboard_state, LDK_KEYCODE_CONTROL))
      break;
    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_TEXT;
    e->window = window;
    e->text_event.character = (u32)wParam;
    e->text_event.repeat = (lParam & (1L << 30)) != 0;
    switch (wParam)
    {
    case VK_BACK:
      e->text_event.type = LDK_TEXT_EVENT_BACKSPACE;
      break;
    case VK_RETURN:
      e->text_event.type = LDK_TEXT_EVENT_RETURN;
      break;
    default:
      e->text_event.type = LDK_TEXT_EVENT_CHARACTER_INPUT;
      break;
    }
  }
  break;

  case WM_SIZE:
  {
    if (window && window->custom_titlebar)
      window->drag_rect = ldk_rect(0, 0, 0, 0);

    // WM_SIZE is sent a lot of times in a row and would easily overflow our
    // event buffer. We just update the last event if it is a
    // LDK_EVENT_TYPE_WINDOW instead of adding a new event
    LDKEvent *e = NULL;
    u32 lastEventIndex = s_oswin32.events_count - 1;
    if (s_oswin32.events_count > 0 &&
        s_oswin32.events[lastEventIndex].type == LDK_EVENT_TYPE_WINDOW)
    {
      if (s_oswin32.events[lastEventIndex].window_event.type ==
          LDK_WINDOW_EVENT_RESIZED)
        e = &s_oswin32.events[lastEventIndex];
    }

    if (e == NULL)
      e = s_win32_event_new();

    e->type = LDK_EVENT_TYPE_WINDOW;
    e->window = window;
    e->window_event.type = wParam == SIZE_MAXIMIZED ? LDK_WINDOW_EVENT_MAXIMIZED
                           : wParam == SIZE_MINIMIZED
                               ? LDK_WINDOW_EVENT_MINIMIZED
                               : LDK_WINDOW_EVENT_RESIZED;
    e->window_event.width = LOWORD(lParam);
    e->window_event.height = HIWORD(lParam);
  }
  break;

  case WM_SYSCHAR:
    // Alt shortcuts are handled as keyboard events, not text input.
    if (wParam == VK_SPACE)
      return DefWindowProc(hwnd, uMsg, wParam, lParam);
    break;

  case WM_SYSKEYDOWN:
  case WM_SYSKEYUP:
  case WM_KEYDOWN:
  case WM_KEYUP:
  {
    i32 isDown = !(lParam & (1 << 31)); // 0 = pressed, 1 = released
    i32 wasDown = (lParam & (1 << 30)) != 0;
    i32 state = (((isDown ^ wasDown) << 1) | isDown);
    i16 vkCode = (i16)wParam;
    if (vkCode == LDK_KEYCODE_CONTROL)
    {
      // Ctrl's extended-key bit distinguishes right from left Ctrl.
      LDKKeycode side = (lParam & (1L << 24))
          ? LDK_KEYCODE_RIGHT_CONTROL : LDK_KEYCODE_LEFT_CONTROL;
      u8 previous = s_oswin32.keyboard_state.key[LDK_KEYCODE_CONTROL] &
          LDK_KEYBOARD_PRESSED_BIT;
      s_oswin32.keyboard_state.key[side] = (u8)state;
      u8 pressed = (s_oswin32.keyboard_state.key[LDK_KEYCODE_LEFT_CONTROL] |
          s_oswin32.keyboard_state.key[LDK_KEYCODE_RIGHT_CONTROL]) &
          LDK_KEYBOARD_PRESSED_BIT;
      s_oswin32.keyboard_state.key[LDK_KEYCODE_CONTROL] =
          pressed | ((previous ^ pressed) << 1);
    }
    else
    {
      s_oswin32.keyboard_state.key[vkCode] = (u8)state;
    }

    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_KEYBOARD;
    e->window = window;
    e->keyboard_event.type = (wasDown && !isDown) ? LDK_KEYBOARD_EVENT_KEY_UP
                             : (!wasDown && isDown)
                                 ? LDK_KEYBOARD_EVENT_KEY_DOWN
                                 : LDK_KEYBOARD_EVENT_KEY_HOLD;

    e->keyboard_event.keyCode = vkCode;
    e->keyboard_event.ctrl_is_down =
        (s_oswin32.keyboard_state.key[LDK_KEYCODE_CONTROL] &
            LDK_KEYBOARD_PRESSED_BIT) != 0;
    e->keyboard_event.shift_is_down =
        s_oswin32.keyboard_state.key[LDK_KEYCODE_SHIFT];
    e->keyboard_event.alt_is_down =
        (s_oswin32.keyboard_state.key[LDK_KEYCODE_ALT] &
            LDK_KEYBOARD_PRESSED_BIT) != 0;

    // Preserve native close and system-menu shortcuts.
    if (uMsg == WM_SYSKEYDOWN && (wParam == VK_F4 || wParam == VK_SPACE))
      return DefWindowProc(hwnd, uMsg, wParam, lParam);
  }
  break;

  case WM_MOUSEWHEEL:
  {
    // A wheel event may be sent to the focus window, not necessarily the window
    // under the cursor. Becasue of that we must to explicitly convert it to
    // client space first. Also because of that I lost hours chasing a stupid
    // IMGUI bug. Thanks Microsoft.
    POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ScreenToClient(hwnd, &pt);

    i32 delta = GET_WHEEL_DELTA_WPARAM(wParam);
    s_oswin32.mouse_state.wheel_delta = delta;

    // update cursor position
    i32 last_x = s_oswin32.mouse_state.cursor.x;
    i32 last_y = s_oswin32.mouse_state.cursor.y;
    s_oswin32.mouse_state.cursor.x = pt.x;
    s_oswin32.mouse_state.cursor.y = pt.y;
    s_oswin32.mouse_state.cursor_relative.x =
        s_oswin32.mouse_state.cursor.x - last_x;
    s_oswin32.mouse_state.cursor_relative.y =
        s_oswin32.mouse_state.cursor.y - last_y;

    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_MOUSE_WHEEL;
    e->window = window;
    e->mouse_event.wheel_delta = delta;
    e->mouse_event.type = delta >= 0 ? LDK_MOUSE_EVENT_WHEEL_FORWARD
                                     : LDK_MOUSE_EVENT_WHEEL_BACKWARD;
    e->mouse_event.cursorX = pt.x;
    e->mouse_event.cursorY = pt.y;
    e->mouse_event.xRel = s_oswin32.mouse_state.cursor_relative.x;
    e->mouse_event.yRel = s_oswin32.mouse_state.cursor_relative.y;

    ScreenToClient(hwnd, &pt);
  }
  break;

  case WM_MOUSEMOVE:
  {
    i32 last_x = s_oswin32.mouse_state.cursor.x;
    i32 last_y = s_oswin32.mouse_state.cursor.y;
    s_oswin32.mouse_state.cursor.x = GET_X_LPARAM(lParam);
    s_oswin32.mouse_state.cursor.y = GET_Y_LPARAM(lParam);
    s_oswin32.mouse_state.cursor_relative.x =
        s_oswin32.mouse_state.cursor.x - last_x;
    s_oswin32.mouse_state.cursor_relative.y =
        s_oswin32.mouse_state.cursor.y - last_y;

    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_MOUSE_MOVE;
    e->mouse_event.xRel = e->mouse_event.cursorX - last_x;
    e->mouse_event.yRel = e->mouse_event.cursorY - last_y;
    e->window = window;
    e->mouse_event.type = LDK_MOUSE_EVENT_MOVE;
    e->mouse_event.cursorX = GET_X_LPARAM(lParam);
    e->mouse_event.cursorY = GET_Y_LPARAM(lParam);
    e->mouse_event.xRel = s_oswin32.mouse_state.cursor_relative.x;
    e->mouse_event.yRel = s_oswin32.mouse_state.cursor_relative.y;
  }
  break;

  case WM_XBUTTONDOWN:
  case WM_XBUTTONUP:
    if (mouse_button_id == -1)
      mouse_button_id = GET_XBUTTON_WPARAM(wParam) == XBUTTON1
                            ? LDK_MOUSE_BUTTON_EXTRA_0
                            : LDK_MOUSE_BUTTON_EXTRA_1;
    return_value = TRUE;
  case WM_LBUTTONDOWN:
  case WM_LBUTTONUP:
    if (mouse_button_id == -1)
      mouse_button_id = LDK_MOUSE_BUTTON_LEFT;
  case WM_MBUTTONDOWN:
  case WM_MBUTTONUP:
    if (mouse_button_id == -1)
      mouse_button_id = LDK_MOUSE_BUTTON_MIDDLE;
  case WM_RBUTTONDOWN:
  case WM_RBUTTONUP:
  {
    if (mouse_button_id == -1)
      mouse_button_id = LDK_MOUSE_BUTTON_RIGHT;

    is_mouse_button_down_event =
        uMsg == WM_XBUTTONDOWN || uMsg == WM_LBUTTONDOWN ||
        uMsg == WM_MBUTTONDOWN || uMsg == WM_RBUTTONDOWN;

    s_win32_mouse_button_state_update(
        LDK_MOUSE_BUTTON_LEFT, (wParam & MK_LBUTTON) != 0);
    s_win32_mouse_button_state_update(
        LDK_MOUSE_BUTTON_RIGHT, (wParam & MK_RBUTTON) != 0);
    s_win32_mouse_button_state_update(
        LDK_MOUSE_BUTTON_MIDDLE, (wParam & MK_MBUTTON) != 0);
    s_win32_mouse_button_state_update(
        LDK_MOUSE_BUTTON_EXTRA_0, (wParam & MK_XBUTTON1) != 0);
    s_win32_mouse_button_state_update(
        LDK_MOUSE_BUTTON_EXTRA_1, (wParam & MK_XBUTTON2) != 0);

    // update cursor position
    i32 last_x = s_oswin32.mouse_state.cursor.x;
    i32 last_y = s_oswin32.mouse_state.cursor.y;
    s_oswin32.mouse_state.cursor.x = GET_X_LPARAM(lParam);
    s_oswin32.mouse_state.cursor.y = GET_Y_LPARAM(lParam);
    s_oswin32.mouse_state.cursor_relative.x =
        s_oswin32.mouse_state.cursor.x - last_x;
    s_oswin32.mouse_state.cursor_relative.y =
        s_oswin32.mouse_state.cursor.y - last_y;

    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_MOUSE_BUTTON;
    e->window = window;
    e->mouse_event.type = is_mouse_button_down_event
                              ? LDK_MOUSE_EVENT_BUTTON_DOWN
                              : LDK_MOUSE_EVENT_BUTTON_UP;
    e->mouse_event.mouse_button = mouse_button_id;
    e->mouse_event.cursorX = GET_X_LPARAM(lParam);
    e->mouse_event.cursorY = GET_Y_LPARAM(lParam);
    e->mouse_event.xRel = s_oswin32.mouse_state.cursor_relative.x;
    e->mouse_event.yRel = s_oswin32.mouse_state.cursor_relative.y;
  }
  break;

  case WM_CLOSE:
  {
    LDKEvent *e = s_win32_event_new();
    e->type = LDK_EVENT_TYPE_WINDOW;
    e->window_event.type = LDK_WINDOW_EVENT_CLOSE;
    e->window = window;
  }
  break;
  default:
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
  }
  return return_value;
}

// ---------------------------------------------------------------------------
// Graphics
// ---------------------------------------------------------------------------

LDKGCtx ldk_os_graphics_context_opengl_create(
    i32 version_major, i32 version_minor, i32 color_bits, i32 depth_bits)
{
  s_opengl_init(WIN32_GRAPHICS_API_OPENGL, version_major, version_minor,
      color_bits, depth_bits);
  return &s_graphicsAPIInfo;
}

LDKGCtx ldk_os_graphics_context_opengles_create(
    i32 version_major, i32 version_minor, i32 color_bits, i32 depth_bits)
{
  s_opengl_init(WIN32_GRAPHICS_API_OPENGLES, version_major, version_minor,
      color_bits, depth_bits);
  return &s_graphicsAPIInfo;
}

void ldk_os_graphics_context_make_current(LDKWindow window, LDKGCtx context)
{
  HDC dc = ((LDKWin32Window *)window)->dc;
  X_ASSERT(context == &s_graphicsAPIInfo);
  if (s_graphics_api_is_opengl(s_graphicsAPIInfo.api) &&
      wglMakeCurrent(dc, s_graphicsAPIInfo.gl.rc))
  {
    s_opengl_vsync_apply();
  }
}

bool ldk_os_graphics_vsync_set(bool vsync)
{
  if (!s_graphics_api_is_opengl(s_graphicsAPIInfo.api))
  {
    return false;
  }

  bool previous = s_graphicsAPIInfo.gl.vsync;
  s_graphicsAPIInfo.gl.vsync = vsync;
  if (s_opengl_vsync_apply())
    return true;
  s_graphicsAPIInfo.gl.vsync = previous;
  return false;
}

i32 ldk_os_graphics_vsync_get(void)
{
  if (s_graphics_api_is_opengl(s_graphicsAPIInfo.api))
  {
    if (s_graphicsAPIInfo.gl.wglGetSwapIntervalEXT)
      return s_graphicsAPIInfo.gl.wglGetSwapIntervalEXT();
    if (s_graphicsAPIInfo.gl.wglSwapIntervalEXT)
      return s_graphicsAPIInfo.gl.vsync;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Shared Library interface
// ---------------------------------------------------------------------------

LDKLibrary *ldk_os_library_load(const char *path)
{
  return (void *)LoadLibrary(path);
}

bool ldk_os_library_unload(LDKLibrary *library)
{
  return FreeLibrary(library);
}

void *ldk_os_library_fuction_ptr_get(LDKLibrary *library, const char *name)
{
  return (void *)GetProcAddress(library, name);
}


// ---------------------------------------------------------------------------
// Process
// ---------------------------------------------------------------------------

static wchar_t *s_utf8_to_wide(const char *text)
{
  wchar_t *wide;
  int length;

  if (text == NULL)
  {
    return NULL;
  }

  length = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
  if (length == 0)
  {
    return NULL;
  }

  wide = malloc((size_t)length * sizeof(*wide));
  if (wide == NULL)
  {
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
  }

  if (MultiByteToWideChar(
          CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length) == 0)
  {
    free(wide);
    return NULL;
  }

  return wide;
}

LDKOSProcessResult ldk_os_process_run(const LDKOSProcessDesc *desc)
{
  LDKOSProcessResult result = {0};
  PROCESS_INFORMATION process_info = {0};
  STARTUPINFOW startup_info = {0};
  char *command_line_utf8;
  wchar_t *command_line;
  wchar_t *executable;
  wchar_t *working_directory;
  const char *arguments;
  size_t command_line_size;
  DWORD creation_flags;
  DWORD wait_result;
  DWORD exit_code;

  if (desc == NULL || desc->executable == NULL || desc->executable[0] == 0)
  {
    return result;
  }

  arguments = desc->arguments != NULL ? desc->arguments : "";
  command_line_size = strlen(desc->executable) + strlen(arguments) + 5;
  command_line_utf8 = malloc(command_line_size);
  if (command_line_utf8 == NULL)
  {
    return result;
  }

  if (arguments[0] != 0)
  {
    snprintf(command_line_utf8, command_line_size, "\"%s\" %s",
        desc->executable, arguments);
  }
  else
  {
    snprintf(
        command_line_utf8, command_line_size, "\"%s\"", desc->executable);
  }

  executable = s_utf8_to_wide(desc->executable);
  command_line = s_utf8_to_wide(command_line_utf8);
  working_directory =
      desc->working_directory != NULL && desc->working_directory[0] != 0
          ? s_utf8_to_wide(desc->working_directory)
          : NULL;
  free(command_line_utf8);

  if (executable == NULL || command_line == NULL ||
      (desc->working_directory != NULL && desc->working_directory[0] != 0 &&
          working_directory == NULL))
  {
    result.os_error = (u32)GetLastError();
    free(executable);
    free(command_line);
    free(working_directory);
    return result;
  }

  startup_info.cb = sizeof(startup_info);
  creation_flags = desc->new_console ? CREATE_NEW_CONSOLE : 0;

  if (!CreateProcessW(executable, command_line, NULL, NULL, FALSE,
          creation_flags, NULL, working_directory, &startup_info,
          &process_info))
  {
    result.os_error = (u32)GetLastError();
    free(executable);
    free(command_line);
    free(working_directory);
    return result;
  }

  free(executable);
  free(command_line);
  free(working_directory);
  result.started = true;

  wait_result = WaitForSingleObject(process_info.hProcess, INFINITE);
  if (wait_result != WAIT_OBJECT_0)
  {
    result.os_error = wait_result == WAIT_FAILED ? (u32)GetLastError() : 0;
    CloseHandle(process_info.hThread);
    CloseHandle(process_info.hProcess);
    return result;
  }

  if (!GetExitCodeProcess(process_info.hProcess, &exit_code))
  {
    result.os_error = (u32)GetLastError();
    CloseHandle(process_info.hThread);
    CloseHandle(process_info.hProcess);
    return result;
  }

  result.completed = true;
  result.exit_code = (u32)exit_code;

  CloseHandle(process_info.hThread);
  CloseHandle(process_info.hProcess);
  return result;
}


LDKOSProcessResult ldk_os_process_launch(const LDKOSProcessDesc *desc)
{
  LDKOSProcessResult result = {0};
  PROCESS_INFORMATION process_info = {0};
  STARTUPINFOW startup_info = {0};
  char *command_line_utf8;
  wchar_t *command_line;
  wchar_t *executable;
  wchar_t *working_directory;
  const char *arguments;
  size_t command_line_size;
  DWORD creation_flags;

  if (desc == NULL || desc->executable == NULL || desc->executable[0] == 0)
  {
    return result;
  }

  arguments = desc->arguments != NULL ? desc->arguments : "";
  command_line_size = strlen(desc->executable) + strlen(arguments) + 5;
  command_line_utf8 = malloc(command_line_size);
  if (command_line_utf8 == NULL)
  {
    return result;
  }

  if (arguments[0] != 0)
  {
    snprintf(command_line_utf8, command_line_size, "\"%s\" %s",
        desc->executable, arguments);
  }
  else
  {
    snprintf(
        command_line_utf8, command_line_size, "\"%s\"", desc->executable);
  }

  executable = s_utf8_to_wide(desc->executable);
  command_line = s_utf8_to_wide(command_line_utf8);
  working_directory =
      desc->working_directory != NULL && desc->working_directory[0] != 0
          ? s_utf8_to_wide(desc->working_directory)
          : NULL;
  free(command_line_utf8);

  if (executable == NULL || command_line == NULL ||
      (desc->working_directory != NULL && desc->working_directory[0] != 0 &&
          working_directory == NULL))
  {
    result.os_error = (u32)GetLastError();
    free(executable);
    free(command_line);
    free(working_directory);
    return result;
  }

  startup_info.cb = sizeof(startup_info);
  creation_flags = desc->new_console ? CREATE_NEW_CONSOLE : 0;

  if (!CreateProcessW(executable, command_line, NULL, NULL, FALSE,
          creation_flags, NULL, working_directory, &startup_info,
          &process_info))
  {
    result.os_error = (u32)GetLastError();
    free(executable);
    free(command_line);
    free(working_directory);
    return result;
  }

  free(executable);
  free(command_line);
  free(working_directory);
  result.started = true;

  CloseHandle(process_info.hThread);
  CloseHandle(process_info.hProcess);
  return result;
}

bool ldk_os_open_default(const char *path)
{
  wchar_t *wide_path;
  HINSTANCE result;

  if (path == NULL || path[0] == 0)
  {
    return false;
  }

  wide_path = s_utf8_to_wide(path);
  if (wide_path == NULL)
  {
    return false;
  }

  result = ShellExecuteW(NULL, L"open", wide_path, NULL, NULL, SW_SHOWNORMAL);
  free(wide_path);
  return (INT_PTR)result > 32;
}


struct LDKOSProcess
{
  HANDLE process_handle;
  HANDLE job_handle;
  HANDLE output_read_handle;
  LDKOSProcessResult result;
  bool cancelled;
  bool io_failed;
};

static wchar_t *s_process_utf8_to_wide(const char *text)
{
  wchar_t *wide;
  int length;

  if (text == NULL)
  {
    return NULL;
  }

  length = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
  if (length == 0)
  {
    return NULL;
  }

  wide = malloc((size_t)length * sizeof(*wide));
  if (wide == NULL)
  {
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
  }

  if (MultiByteToWideChar(
          CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length) == 0)
  {
    free(wide);
    return NULL;
  }

  return wide;
}

static char *s_process_command_line_create(const LDKOSProcessDesc *desc)
{
  const char *arguments;
  char *command_line;
  size_t command_line_size;

  arguments = desc->arguments != NULL ? desc->arguments : "";
  command_line_size = strlen(desc->executable) + strlen(arguments) + 5;
  command_line = malloc(command_line_size);
  if (command_line == NULL)
  {
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
  }

  if (arguments[0] != 0)
  {
    snprintf(command_line, command_line_size, "\"%s\" %s",
        desc->executable, arguments);
  }
  else
  {
    snprintf(command_line, command_line_size, "\"%s\"", desc->executable);
  }

  return command_line;
}

static bool s_process_job_create(HANDLE *out_job)
{
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION job_info = {0};
  HANDLE job;

  job = CreateJobObjectW(NULL, NULL);
  if (job == NULL)
  {
    return false;
  }

  job_info.BasicLimitInformation.LimitFlags =
      JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
          &job_info, sizeof(job_info)))
  {
    CloseHandle(job);
    return false;
  }

  *out_job = job;
  return true;
}

static void s_process_start_cleanup(HANDLE process_handle,
    HANDLE thread_handle, HANDLE job_handle, HANDLE output_read_handle,
    HANDLE output_write_handle, HANDLE input_handle)
{
  if (thread_handle != NULL)
  {
    CloseHandle(thread_handle);
  }

  if (process_handle != NULL)
  {
    CloseHandle(process_handle);
  }

  if (job_handle != NULL)
  {
    CloseHandle(job_handle);
  }

  if (output_read_handle != NULL)
  {
    CloseHandle(output_read_handle);
  }

  if (output_write_handle != NULL)
  {
    CloseHandle(output_write_handle);
  }

  if (input_handle != NULL && input_handle != INVALID_HANDLE_VALUE)
  {
    CloseHandle(input_handle);
  }
}

LDKOSProcess *ldk_os_process_start(
    const LDKOSProcessDesc *desc, LDKOSProcessResult *out_result)
{
  LDKOSProcessResult result = {0};
  PROCESS_INFORMATION process_info = {0};
  STARTUPINFOW startup_info = {0};
  SECURITY_ATTRIBUTES security_attributes = {0};
  LDKOSProcess *process = NULL;
  char *command_line_utf8 = NULL;
  wchar_t *command_line = NULL;
  wchar_t *executable = NULL;
  wchar_t *working_directory = NULL;
  HANDLE output_read_handle = NULL;
  HANDLE output_write_handle = NULL;
  HANDLE input_handle = INVALID_HANDLE_VALUE;
  HANDLE job_handle = NULL;
  DWORD creation_flags;
  DWORD error;

  if (out_result != NULL)
  {
    *out_result = result;
  }

  if (desc == NULL || desc->executable == NULL || desc->executable[0] == 0)
  {
    return NULL;
  }

  security_attributes.nLength = sizeof(security_attributes);
  security_attributes.bInheritHandle = TRUE;

  if (!CreatePipe(&output_read_handle, &output_write_handle,
          &security_attributes, 0))
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  if (!SetHandleInformation(
          output_read_handle, HANDLE_FLAG_INHERIT, 0))
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  input_handle = CreateFileW(L"NUL", GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE, &security_attributes, OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL, NULL);
  if (input_handle == INVALID_HANDLE_VALUE)
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  if (!s_process_job_create(&job_handle))
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  command_line_utf8 = s_process_command_line_create(desc);
  if (command_line_utf8 == NULL)
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  executable = s_process_utf8_to_wide(desc->executable);
  command_line = s_process_utf8_to_wide(command_line_utf8);
  working_directory =
      desc->working_directory != NULL && desc->working_directory[0] != 0
          ? s_process_utf8_to_wide(desc->working_directory)
          : NULL;

  if (executable == NULL || command_line == NULL ||
      (desc->working_directory != NULL && desc->working_directory[0] != 0 &&
          working_directory == NULL))
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  startup_info.cb = sizeof(startup_info);
  startup_info.dwFlags = STARTF_USESTDHANDLES;
  startup_info.hStdInput = input_handle;
  startup_info.hStdOutput = output_write_handle;
  startup_info.hStdError = output_write_handle;

  creation_flags = CREATE_SUSPENDED;
  if (desc->new_console)
  {
    creation_flags |= CREATE_NEW_CONSOLE;
  }

  if (!CreateProcessW(executable, command_line, NULL, NULL, TRUE,
          creation_flags, NULL, working_directory, &startup_info,
          &process_info))
  {
    result.os_error = (u32)GetLastError();
    goto fail;
  }

  if (!AssignProcessToJobObject(job_handle, process_info.hProcess))
  {
    result.os_error = (u32)GetLastError();
    TerminateProcess(process_info.hProcess, result.os_error);
    goto fail;
  }

  if (ResumeThread(process_info.hThread) == (DWORD)-1)
  {
    result.os_error = (u32)GetLastError();
    TerminateJobObject(job_handle, result.os_error);
    goto fail;
  }

  process = calloc(1, sizeof(*process));
  if (process == NULL)
  {
    result.os_error = ERROR_NOT_ENOUGH_MEMORY;
    TerminateJobObject(job_handle, result.os_error);
    goto fail;
  }

  result.started = true;
  process->process_handle = process_info.hProcess;
  process->job_handle = job_handle;
  process->output_read_handle = output_read_handle;
  process->result = result;

  CloseHandle(process_info.hThread);
  CloseHandle(output_write_handle);
  CloseHandle(input_handle);
  free(command_line_utf8);
  free(executable);
  free(command_line);
  free(working_directory);

  if (out_result != NULL)
  {
    *out_result = result;
  }

  return process;

fail:
  error = result.os_error != 0 ? result.os_error : (u32)GetLastError();
  result.os_error = (u32)error;

  if (process != NULL)
  {
    free(process);
  }

  s_process_start_cleanup(process_info.hProcess, process_info.hThread,
      job_handle, output_read_handle, output_write_handle, input_handle);
  free(command_line_utf8);
  free(executable);
  free(command_line);
  free(working_directory);

  if (out_result != NULL)
  {
    *out_result = result;
  }

  return NULL;
}

size_t ldk_os_process_output_read(
    LDKOSProcess *process, char *out_buffer, size_t buffer_size)
{
  DWORD available = 0;
  DWORD bytes_read = 0;
  DWORD bytes_to_read;
  DWORD error;

  if (process == NULL || out_buffer == NULL || buffer_size == 0 ||
      process->output_read_handle == NULL)
  {
    return 0;
  }

  if (!PeekNamedPipe(process->output_read_handle, NULL, 0, NULL,
          &available, NULL))
  {
    error = GetLastError();
    if (error != ERROR_BROKEN_PIPE)
    {
      process->result.os_error = (u32)error;
      process->io_failed = true;
    }
    return 0;
  }

  if (available == 0)
  {
    return 0;
  }

  bytes_to_read = available < buffer_size ? available : (DWORD)buffer_size;
  if (!ReadFile(process->output_read_handle, out_buffer, bytes_to_read,
          &bytes_read, NULL))
  {
    error = GetLastError();
    if (error != ERROR_BROKEN_PIPE)
    {
      process->result.os_error = (u32)error;
      process->io_failed = true;
    }
    return 0;
  }

  return (size_t)bytes_read;
}

bool ldk_os_process_poll(
    LDKOSProcess *process, LDKOSProcessResult *out_result)
{
  DWORD wait_result;
  DWORD exit_code;

  if (process == NULL)
  {
    return false;
  }

  if (process->io_failed)
  {
    if (out_result != NULL)
    {
      *out_result = process->result;
    }
    return false;
  }

  if (!process->result.completed)
  {
    wait_result = WaitForSingleObject(process->process_handle, 0);
    if (wait_result == WAIT_OBJECT_0)
    {
      if (!GetExitCodeProcess(process->process_handle, &exit_code))
      {
        process->result.os_error = (u32)GetLastError();
        if (out_result != NULL)
        {
          *out_result = process->result;
        }
        return false;
      }

      process->result.completed = true;
      process->result.exit_code = (u32)exit_code;
    }
    else if (wait_result == WAIT_FAILED)
    {
      process->result.os_error = (u32)GetLastError();
      if (out_result != NULL)
      {
        *out_result = process->result;
      }
      return false;
    }
  }

  if (out_result != NULL)
  {
    *out_result = process->result;
  }
  return true;
}

bool ldk_os_process_cancel(LDKOSProcess *process)
{
  LDKOSProcessResult result;

  if (process == NULL || process->cancelled)
  {
    return false;
  }

  if (!ldk_os_process_poll(process, &result) || result.completed)
  {
    return false;
  }

  if (!TerminateJobObject(process->job_handle, ERROR_CANCELLED))
  {
    process->result.os_error = (u32)GetLastError();
    return false;
  }

  process->cancelled = true;
  return true;
}

bool ldk_os_process_was_cancelled(const LDKOSProcess *process)
{
  return process != NULL && process->cancelled;
}

void ldk_os_process_destroy(LDKOSProcess *process)
{
  DWORD wait_result;

  if (process == NULL)
  {
    return;
  }

  if (process->process_handle != NULL && !process->result.completed)
  {
    wait_result = WaitForSingleObject(process->process_handle, 0);
    if (wait_result == WAIT_TIMEOUT && process->job_handle != NULL)
    {
      TerminateJobObject(process->job_handle, ERROR_CANCELLED);
      WaitForSingleObject(process->process_handle, INFINITE);
    }
  }

  if (process->output_read_handle != NULL)
  {
    CloseHandle(process->output_read_handle);
  }
  if (process->process_handle != NULL)
  {
    CloseHandle(process->process_handle);
  }
  if (process->job_handle != NULL)
  {
    CloseHandle(process->job_handle);
  }

  free(process);
}



// ---------------------------------------------------------------------------
// System Cursor
// ---------------------------------------------------------------------------

void ldk_os_cursor_type_set(LDKCursorType type)
{
  LPCSTR cursor = IDC_ARROW;
  switch (type)
  {
  case LDK_CURSOR_ARROW:
    cursor = IDC_ARROW;
    break;
  case LDK_CURSOR_TEXT_SELECT:
    cursor = IDC_IBEAM;
    break;
  case LDK_CURSOR_SIZE_NWSE:
    cursor = IDC_SIZENWSE;
    break;
  case LDK_CURSOR_SIZE_NESW:
    cursor = IDC_SIZENESW;
    break;
  case LDK_CURSOR_SIZE_WE:
    cursor = IDC_SIZEWE;
    break;
  case LDK_CURSOR_SIZE_NS:
    cursor = IDC_SIZENS;
    break;
  default:
    cursor = IDC_ARROW;
    break;
  }

  s_oswin32.cursor_type = type;
  if (s_oswin32.mouse_capture_window)
  {
    SetCursor(NULL);
    return;
  }
  HCURSOR hcursor = LoadCursor(NULL, cursor);
  SetCursor(hcursor);
}

LDKCursorType ldk_os_cursor_type_get()
{
  return s_oswin32.cursor_type;
}

bool ldk_os_mouse_capture_begin(LDKWindow window, LDKPoint center)
{
  return ldk_os_mouse_capture_begin_owned(window, center,
      &s_legacy_mouse_capture_owner);
}

bool ldk_os_mouse_capture_begin_owned(LDKWindow window, LDKPoint center,
    const void *owner)
{
  RECT rect;
  POINT top_left;
  POINT bottom_right;
  POINT position = {center.x, center.y};
  POINT previous;
  HWND hwnd = window ? ((LDKWin32Window *)window)->handle : NULL;

  if (!owner || !hwnd || GetForegroundWindow() != hwnd || IsIconic(hwnd))
  {
    return false;
  }
  if (s_oswin32.mouse_capture_window)
  {
    if (s_oswin32.mouse_capture_owner != owner)
    {
      return false;
    }
    s_mouse_capture_end();
  }
  if (!GetClientRect(hwnd, &rect) || rect.right <= 0 || rect.bottom <= 0 ||
      center.x < 0 || center.y < 0 || center.x >= rect.right ||
      center.y >= rect.bottom || !GetCursorPos(&previous))
  {
    return false;
  }
  top_left = (POINT){rect.left, rect.top};
  bottom_right = (POINT){rect.right, rect.bottom};
  if (!ClientToScreen(hwnd, &top_left) ||
      !ClientToScreen(hwnd, &bottom_right) ||
      !ClientToScreen(hwnd, &position))
  {
    return false;
  }
  rect = (RECT){top_left.x, top_left.y, bottom_right.x, bottom_right.y};
  if (!ClipCursor(&rect))
  {
    return false;
  }
  if (!SetCursorPos(position.x, position.y))
  {
    ClipCursor(NULL);
    return false;
  }
  s_oswin32.mouse_capture_window = hwnd;
  s_oswin32.mouse_capture_owner = owner;
  s_oswin32.mouse_capture_client_center = center;
  s_oswin32.mouse_capture_center = position;
  s_oswin32.mouse_capture_previous = previous;
  SetCursor(NULL);
  return true;
}

bool ldk_os_mouse_capture_is_active_owned(const void *owner)
{
  return owner && s_oswin32.mouse_capture_window &&
      s_oswin32.mouse_capture_owner == owner;
}

bool ldk_os_mouse_capture_delta(LDKPoint *out_delta)
{
  return ldk_os_mouse_capture_delta_owned(out_delta,
      &s_legacy_mouse_capture_owner);
}

bool ldk_os_mouse_capture_delta_owned(LDKPoint *out_delta, const void *owner)
{
  POINT position;
  POINT center = s_oswin32.mouse_capture_center;
  if (!out_delta || !ldk_os_mouse_capture_is_active_owned(owner))
  {
    return false;
  }
  *out_delta = (LDKPoint){0, 0};
  HWND hwnd = s_oswin32.mouse_capture_window;
  POINT current_center = {s_oswin32.mouse_capture_client_center.x,
      s_oswin32.mouse_capture_client_center.y};
  /* A moved window invalidates the screen-space clip and warp positions. */
  if (GetForegroundWindow() != hwnd || IsIconic(hwnd) ||
      !ClientToScreen(hwnd, &current_center) ||
      current_center.x != center.x || current_center.y != center.y ||
      !GetCursorPos(&position) || !SetCursorPos(center.x, center.y))
  {
    s_mouse_capture_end();
    return false;
  }
  out_delta->x = position.x - center.x;
  out_delta->y = position.y - center.y;
  return true;
}

void ldk_os_mouse_capture_end(void)
{
  ldk_os_mouse_capture_end_owned(&s_legacy_mouse_capture_owner);
}

void ldk_os_mouse_capture_end_owned(const void *owner)
{
  if (ldk_os_mouse_capture_is_active_owned(owner))
  {
    s_mouse_capture_end();
  }
}

static void s_mouse_capture_end(void)
{
  HWND hwnd = s_oswin32.mouse_capture_window;
  if (!hwnd)
  {
    return;
  }
  s_oswin32.mouse_capture_window = NULL;
  s_oswin32.mouse_capture_owner = NULL;
  ClipCursor(NULL);
  if (GetForegroundWindow() == hwnd)
  {
    POINT previous = s_oswin32.mouse_capture_previous;
    SetCursorPos(previous.x, previous.y);
  }
  ldk_os_cursor_type_set(s_oswin32.cursor_type);
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

void ldk_os_mouse_state_get(LDKMouseState *outState)
{
  memcpy(outState, &s_oswin32.mouse_state, sizeof(LDKMouseState));
}

bool ldk_os_mouse_button_is_pressed(LDKMouseState *state, LDKMouseButton button)
{
  return (state->button[button] & LDK_MOUSE_PRESSED_BIT) ==
         LDK_MOUSE_PRESSED_BIT;
}

bool ldk_os_mouse_button_down(LDKMouseState *state, LDKMouseButton button)
{
  return (state->button[button] & LDK_WIN32_MOUSE_DOWN_THIS_FRAME_BIT) != 0;
}

bool ldk_os_mouse_button_up(LDKMouseState *state, LDKMouseButton button)
{
  return (state->button[button] & LDK_WIN32_MOUSE_UP_THIS_FRAME_BIT) != 0;
}

LDKPoint ldk_os_mouse_cursor(LDKMouseState *state)
{
  return state->cursor;
}

LDKPoint ldk_os_mouse_cursor_relative(LDKMouseState *state)
{
  return state->cursor_relative;
}

i32 ldk_os_mouse_wheel_delta(LDKMouseState *state)
{
  return state->wheel_delta;
}

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

void ldk_os_keyboard_state_get(LDKKeyboardState *outState)
{
  memcpy(outState, &s_oswin32.keyboard_state, sizeof(LDKKeyboardState));
}

bool ldk_os_keyboard_key_is_pressed(LDKKeyboardState *state, LDKKeycode keycode)
{
  return (state->key[keycode] & LDK_KEYBOARD_PRESSED_BIT) ==
         LDK_KEYBOARD_PRESSED_BIT;
}

bool ldk_os_keyboard_key_down(LDKKeyboardState *state, LDKKeycode keycode)
{
  u32 mask = LDK_KEYBOARD_PRESSED_BIT | LDK_KEYBOARD_CHANGED_THIS_FRAME_BIT;
  return (state->key[keycode] & mask) == mask;
}

bool ldk_os_keyboard_key_up(LDKKeyboardState *state, LDKKeycode keycode)
{
  return state->key[keycode] == LDK_KEYBOARD_CHANGED_THIS_FRAME_BIT;
}

// ---------------------------------------------------------------------------
// Joystick
// ---------------------------------------------------------------------------

void ldk_os_joystick_state_get(LDKJoystickState *outState, LDKJoystickID id)
{
  X_ASSERT(id == LDK_JOYSTICK_0 || id == LDK_JOYSTICK_1 ||
           id == LDK_JOYSTICK_2 || id == LDK_JOYSTICK_3);
  memcpy(outState, &s_oswin32.joystick_state[id], sizeof(LDKJoystickState));
}

bool ldk_os_joystick_button_is_pressed(
    LDKJoystickState *state, LDKJoystickButton key)
{
  return state->connected && (state->button[key] & LDK_JOYSTICK_PRESSED_BIT) ==
                                 LDK_JOYSTICK_PRESSED_BIT;
}

bool ldk_os_joystick_button_down(LDKJoystickState *state, LDKJoystickButton key)
{
  u32 mask = LDK_JOYSTICK_PRESSED_BIT | LDK_JOYSTICK_CHANGED_THIS_FRAME_BIT;
  return state->connected && (state->button[key] & mask) == mask;
}

bool ldk_os_joystick_button_up(LDKJoystickState *state, LDKJoystickButton key)
{
  return state->connected &&
         state->button[key] == LDK_JOYSTICK_CHANGED_THIS_FRAME_BIT;
}

float ldk_os_joystick_axis_get(LDKJoystickState *state, LDKJoystickAxis axis)
{
  if (!state->connected)
    return 0.0f;

  return state->axis[axis];
}

u32 ldk_os_joystick_count(void)
{
  u32 count = 0;
  for (u32 i = 0; i < LDK_JOYSTICK_MAX; i++)
  {
    if (s_oswin32.joystick_state[i].connected)
      count++;
  }
  return count;
}

u32 ldk_os_joystick_is_connected(LDKJoystickID id)
{
  const bool connected = (s_oswin32.joystick_state[id].connected);
  return connected;
}

void ldk_os_joystick_vibration_left_set(LDKJoystickID id, float speed)
{
  X_ASSERT(id == LDK_JOYSTICK_0 || id == LDK_JOYSTICK_1 ||
           id == LDK_JOYSTICK_2 || id == LDK_JOYSTICK_3);
  if (!s_oswin32.joystick_state[id].connected)
    return;

  XINPUT_VIBRATION vibration;
  if (speed < 0.0f)
    speed = 0.0f;
  if (speed > 1.0f)
    speed = 1.0f;

  // we store speed as floats
  s_oswin32.joystick_state[id].vibration_left = speed;

  // xinput wants them as short int
  WORD short_int_speed_left = (WORD)(0xFFFF * speed);
  WORD short_int_speed_right =
      (WORD)(s_oswin32.joystick_state[id].vibration_right * 0XFFFF);

  vibration.wLeftMotorSpeed = short_int_speed_left;
  vibration.wRightMotorSpeed = short_int_speed_right;
  s_oswin32.xinput_set_state(id, &vibration);
}

void ldk_os_joystick_vibration_right_set(LDKJoystickID id, float speed)
{
  X_ASSERT(id == LDK_JOYSTICK_0 || id == LDK_JOYSTICK_1 ||
           id == LDK_JOYSTICK_2 || id == LDK_JOYSTICK_3);
  if (!s_oswin32.joystick_state[id].connected)
    return;

  XINPUT_VIBRATION vibration;
  if (speed < 0.0f)
    speed = 0.0f;
  if (speed > 1.0f)
    speed = 1.0f;

  // we store speed as floats
  s_oswin32.joystick_state[id].vibration_right = speed;

  // xinput wants them as short int
  WORD short_int_speed_left =
      (WORD)(s_oswin32.joystick_state[id].vibration_left * 0XFFFF);
  WORD short_int_speed_right = (WORD)(0xFFFF * speed);

  vibration.wLeftMotorSpeed = short_int_speed_left;
  vibration.wRightMotorSpeed = short_int_speed_right;
  s_oswin32.xinput_set_state(id, &vibration);
}

float ldk_os_joystick_vibration_left_get(LDKJoystickID id)
{
  X_ASSERT(id == LDK_JOYSTICK_0 || id == LDK_JOYSTICK_1 ||
           id == LDK_JOYSTICK_2 || id == LDK_JOYSTICK_3);
  return s_oswin32.joystick_state[id].vibration_left;
}

float ldk_os_joystick_vibration_right_get(LDKJoystickID id)
{
  X_ASSERT(id == LDK_JOYSTICK_0 || id == LDK_JOYSTICK_1 ||
           id == LDK_JOYSTICK_2 || id == LDK_JOYSTICK_3);
  return s_oswin32.joystick_state[id].vibration_right;
}

// ---------------------------------------------------------------------------
// Dialogs
// ---------------------------------------------------------------------------

struct LDKOSBusyDialog
{
  HANDLE thread;
  HANDLE stop;
  HANDLE ready;
  wchar_t *title;
  wchar_t *message;
  bool shown;
};

static LRESULT CALLBACK s_win32_busy_dialog_proc(
    HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
  if (message == WM_CLOSE)
    return 0;
  return DefWindowProcW(window, message, wparam, lparam);
}

static DWORD WINAPI s_win32_busy_dialog_thread(LPVOID parameter)
{
  struct LDKOSBusyDialog *request = parameter;
  HMODULE controls = LoadLibraryW(L"comctl32.dll");
  HINSTANCE instance = GetModuleHandleW(NULL);
  const wchar_t *class_name = L"LDKBusyDialog";
  HWND window = NULL;
  HWND label = NULL;
  HWND progress = NULL;
  bool registered = false;
  typedef BOOL (WINAPI *InitControls)(const INITCOMMONCONTROLSEX *);
  InitControls init = controls ?
      (InitControls)GetProcAddress(controls, "InitCommonControlsEx") : NULL;
  INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_PROGRESS_CLASS};
  WNDCLASSW wc = {0};
  RECT area = {0};
  if (!init || !init(&icc))
    goto cleanup;
  wc.lpfnWndProc = s_win32_busy_dialog_proc;
  wc.hInstance = instance;
  wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
  wc.lpszClassName = class_name;
  registered = RegisterClassW(&wc) != 0;
  if (!registered)
    goto cleanup;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
  window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
      class_name, request->title, WS_POPUP | WS_CAPTION,
      area.left + (area.right - area.left - 360) / 2,
      area.top + (area.bottom - area.top - 120) / 2,
      360, 120, NULL, NULL, instance, NULL);
  if (!window)
    goto cleanup;
  label = CreateWindowExW(0, L"STATIC", request->message,
      WS_CHILD | WS_VISIBLE | SS_LEFT, 16, 12, 320, 24,
      window, NULL, instance, NULL);
  progress = CreateWindowExW(0, PROGRESS_CLASSW, NULL,
      WS_CHILD | WS_VISIBLE | PBS_MARQUEE, 16, 44, 320, 18,
      window, NULL, instance, NULL);
  if (!label || !progress)
    goto cleanup;
  SendMessageW(label, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
  SendMessageW(progress, PBM_SETMARQUEE, TRUE, 30);
  ShowWindow(window, SW_SHOWNOACTIVATE);
  RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
  request->shown = true;
  SetEvent(request->ready);
  while (MsgWaitForMultipleObjects(1, &request->stop, FALSE, INFINITE,
      QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
  {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
      if (msg.message == WM_QUIT)
        goto cleanup;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
cleanup:
  if (window)
    DestroyWindow(window);
  if (registered)
    UnregisterClassW(class_name, instance);
  if (controls)
    FreeLibrary(controls);
  SetEvent(request->ready);
  return 0;
}

LDK_API void ldk_os_busy_dialog_close(struct LDKOSBusyDialog *dialog);

LDK_API struct LDKOSBusyDialog *ldk_os_busy_dialog_open(
    const char *title, const char *message)
{
  struct LDKOSBusyDialog *dialog = calloc(1, sizeof(*dialog));
  if (!dialog)
    return NULL;
  dialog->title = s_utf8_to_wide(title ? title : "Working...");
  dialog->message = s_utf8_to_wide(message ? message : "");
  dialog->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
  dialog->ready = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (dialog->title && dialog->message && dialog->stop && dialog->ready)
  {
    dialog->thread = CreateThread(NULL, 0, s_win32_busy_dialog_thread, dialog, 0, NULL);
    if (dialog->thread && WaitForSingleObject(dialog->ready, INFINITE) == WAIT_OBJECT_0 && dialog->shown)
      return dialog;
  }
  ldk_os_busy_dialog_close(dialog);
  return NULL;
}

void ldk_os_busy_dialog_close(struct LDKOSBusyDialog *dialog)
{
  if (!dialog)
    return;
  if (dialog->thread)
  {
    SetEvent(dialog->stop);
    WaitForSingleObject(dialog->thread, INFINITE);
    CloseHandle(dialog->thread);
  }
  if (dialog->ready)
    CloseHandle(dialog->ready);
  if (dialog->stop)
    CloseHandle(dialog->stop);
  free(dialog->title);
  free(dialog->message);
  free(dialog);
}

bool ldk_os_dialog_color_picker_show(LDKWindow owner, rgba32 *color)
{
  static COLORREF custom_colors[16];
  if (!color)
  {
    return false;
  }
  CHOOSECOLORW dialog = {0};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = owner ? ((LDKWin32Window *)owner)->handle : NULL;
  dialog.rgbResult = RGB((*color >> 24) & 255, (*color >> 16) & 255,
      (*color >> 8) & 255);
  dialog.lpCustColors = custom_colors;
  dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
  if (!ChooseColorW(&dialog))
  {
    return false;
  }
  *color = ((u32)GetRValue(dialog.rgbResult) << 24) |
      ((u32)GetGValue(dialog.rgbResult) << 16) |
      ((u32)GetBValue(dialog.rgbResult) << 8) | (*color & 255);
  return true;
}

bool ldk_os_dialog_show_open_file(LDKWindow owner, const char *title,
    const char *filter, XFSPath *out_path)
{
  if (!out_path)
  {
    return false;
  }

  x_fs_path_init(out_path);

  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));

  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner ? ((LDKWin32Window *)owner)->handle : NULL;
  ofn.lpstrTitle = title;
  ofn.lpstrFilter = filter;
  ofn.lpstrFile = out_path->buf;
  ofn.nMaxFile = (DWORD)sizeof(out_path->buf);
  ofn.Flags =
      OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;

  if (!GetOpenFileNameA(&ofn))
  {
    x_fs_path_init(out_path);
    return false;
  }

  out_path->length = strlen(out_path->buf);
  return true;
}


typedef struct LDKWin32FolderDialog
{
  HWND owner;
  const char *title;
  char *out_path;
  size_t out_path_size;
  bool succeeded;
} LDKWin32FolderDialog;

static DWORD WINAPI s_win32_folder_dialog_thread(LPVOID parameter)
{
  LDKWin32FolderDialog *request = (LDKWin32FolderDialog *)parameter;
  IFileOpenDialog *dialog = NULL;
  IShellItem *selected_item = NULL;
  PWSTR selected_path = NULL;
  wchar_t *title = NULL;
  FILEOPENDIALOGOPTIONS options;
  HRESULT hr;

  /*
   * The folder picker runs in its own STA apartment.
   * This isolates it from the COM apartment used by miniaudio
   * or other subsystems on the editor's main thread.
   */
  hr = CoInitializeEx(
      NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  if (FAILED(hr))
  {
    return 0;
  }

  hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL,
      CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&dialog);

  if (FAILED(hr))
  {
    goto cleanup;
  }

  hr = dialog->lpVtbl->GetOptions(dialog, &options);
  if (FAILED(hr))
  {
    goto cleanup;
  }

  hr = dialog->lpVtbl->SetOptions(
      dialog, options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);

  if (FAILED(hr))
  {
    goto cleanup;
  }

  if (request->title && request->title[0])
  {
    title = s_utf8_to_wide(request->title);
    if (!title)
    {
      goto cleanup;
    }

    hr = dialog->lpVtbl->SetTitle(dialog, title);
    if (FAILED(hr))
    {
      goto cleanup;
    }
  }

  hr = dialog->lpVtbl->Show(dialog, request->owner);
  if (FAILED(hr))
  {
    /* Cancellation is not an error. */
    goto cleanup;
  }

  hr = dialog->lpVtbl->GetResult(dialog, &selected_item);
  if (FAILED(hr))
  {
    goto cleanup;
  }

  hr = selected_item->lpVtbl->GetDisplayName(
      selected_item, SIGDN_FILESYSPATH, &selected_path);

  if (FAILED(hr))
  {
    goto cleanup;
  }

  /*
   * Convert the selected filesystem path to UTF-8.
   * Never truncate a path that exceeds the caller's buffer.
   */
  int required_size = WideCharToMultiByte(CP_UTF8,
      WC_ERR_INVALID_CHARS, selected_path, -1, NULL, 0, NULL, NULL);

  if (required_size > 0 &&
      (size_t)required_size <= request->out_path_size)
  {
    int written = WideCharToMultiByte(CP_UTF8,
        WC_ERR_INVALID_CHARS, selected_path, -1,
        request->out_path, required_size, NULL, NULL);

    request->succeeded = written == required_size;
  }

cleanup:
  if (selected_path)
  {
    CoTaskMemFree(selected_path);
  }

  if (selected_item)
  {
    selected_item->lpVtbl->Release(selected_item);
  }

  if (dialog)
  {
    dialog->lpVtbl->Release(dialog);
  }

  free(title);
  CoUninitialize();
  return 0;
}

bool ldk_os_dialog_show_open_folder(LDKWindow owner, const char *title,
    const char *filter, char *out_path, size_t out_path_size)
{
  (void)filter;

  if (!out_path || out_path_size == 0)
  {
    return false;
  }

  out_path[0] = '\0';

  LDKWin32FolderDialog request = {0};
  request.owner = owner ? ((LDKWin32Window *)owner)->handle : NULL;
  request.title = title;
  request.out_path = out_path;
  request.out_path_size = out_path_size;

  HANDLE thread = CreateThread(
      NULL, 0, s_win32_folder_dialog_thread, &request, 0, NULL);

  if (!thread)
  {
    return false;
  }

  /*
   * Keep the owning window's message queue responsive while the
   * dialog runs. A plain WaitForSingleObject() here could deadlock
   * when the dialog sends synchronous messages to its owner.
   *
   * This pumps Win32 messages, not editor frames.
   */
  bool quit_requested = false;
  int quit_code = 0;

  for (;;)
  {
    DWORD wait_result = MsgWaitForMultipleObjectsEx(
        1, &thread, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);

    if (wait_result == WAIT_OBJECT_0)
    {
      break;
    }

    if (wait_result == WAIT_OBJECT_0 + 1)
    {
      MSG message;

      while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
      {
        if (message.message == WM_QUIT)
        {
          quit_requested = true;
          quit_code = (int)message.wParam;
          continue;
        }

        TranslateMessage(&message);
        DispatchMessageW(&message);
      }

      continue;
    }

    /*
     * The thread handle is valid, but if the message wait fails,
     * we must still join the worker before the stack-allocated
     * request can go out of scope.
     */
    WaitForSingleObject(thread, INFINITE);
    break;
  }

  CloseHandle(thread);

  if (quit_requested)
  {
    PostQuitMessage(quit_code);
  }

  return request.succeeded;
}

bool ldk_os_dialog_show_save_file(LDKWindow owner, const char *title,
    const char *filter, XFSPath *out_path)
{
  return ldk_os_dialog_show_save_file_at(owner, title, filter, NULL, out_path);
}

bool ldk_os_dialog_show_save_file_at(LDKWindow owner, const char *title,
    const char *filter, const char *directory, XFSPath *out_path)
{
  if (!out_path)
  {
    return false;
  }

  x_fs_path_init(out_path);

  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));

  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner ? ((LDKWin32Window *)owner)->handle : NULL;
  ofn.lpstrTitle = title;
  ofn.lpstrInitialDir = directory;
  ofn.lpstrFilter = filter;
  ofn.lpstrFile = out_path->buf;
  ofn.nMaxFile = (DWORD)sizeof(out_path->buf);
  ofn.Flags =
      OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_EXPLORER;

  if (!GetSaveFileNameA(&ofn))
  {
    x_fs_path_init(out_path);
    return false;
  }

  out_path->length = strlen(out_path->buf);
  return true;
}

bool ldk_os_dialog_show_yes_no(
    LDKWindow owner, const char *title, const char *message)
{
  int result = MessageBoxA(owner ? ((LDKWin32Window *)owner)->handle : NULL,
      message, title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);

  return result == IDYES;
}

bool ldk_os_dialog_show_ok_cancel(
    LDKWindow owner, const char *title, const char *message)
{
  int result = MessageBoxA(owner ? ((LDKWin32Window *)owner)->handle : NULL,
      message, title, MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);

  return result == IDOK;
}

bool ldk_os_dialog_show_ok(
    LDKWindow owner, const char *title, const char *message)
{
  int result = MessageBoxA(owner ? ((LDKWin32Window *)owner)->handle : NULL,
      message, title, MB_OK | MB_ICONINFORMATION);

  return result == IDOK;
}

bool ldk_os_dialog_show_error(
    LDKWindow owner, const char *title, const char *message)
{
  int result = MessageBoxA(owner ? ((LDKWin32Window *)owner)->handle : NULL,
      message, title, MB_OK | MB_ICONERROR);

  return result == IDOK;
}
