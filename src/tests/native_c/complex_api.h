#ifndef LDK_TEST_COMPLEX
#define LDK_TEST_COMPLEX
#include <ldk_script.h>
//@node pure array=values:count
float game_sum(const float *values, u32 count);
//@node pure output=other
float game_split(float input, float *other);
//@array
typedef struct GameFloats { u32 count; float values[4]; } GameFloats;
//@node pure
GameFloats game_arr(GameFloats input);
#endif
