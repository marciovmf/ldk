/* Pure package and GUID syntax shared by the engine, Box and script tools. */
#include <module/ldk_asset_source.h>
#include <ctype.h>
#include <string.h>

static bool s_package_path_component_valid(
    const char *component, size_t length)
{
  if (length == 0)
  {
    return false;
  }

  if (length == 1 && component[0] == '.')
  {
    return false;
  }

  if (length == 2 && component[0] == '.' && component[1] == '.')
  {
    return false;
  }

  return true;
}

bool ldk_package_path_is_valid(const char *path)
{
  size_t length;
  size_t component_start;

  if (path == NULL || path[0] == 0)
  {
    return false;
  }

  length = strlen(path);
  if (length > LDK_PACKAGE_PATH_MAX_LENGTH)
  {
    return false;
  }

  if (path[0] == '/' || path[length - 1] == '/')
  {
    return false;
  }

  component_start = 0;
  for (size_t i = 0; i <= length; ++i)
  {
    char c = path[i];

    if (c == '\\' || c == ':')
    {
      return false;
    }

    if (c == '/' || c == 0)
    {
      if (!s_package_path_component_valid(
              path + component_start, i - component_start))
      {
        return false;
      }
      component_start = i + 1;
    }
  }

  return true;
}

bool ldk_asset_reference_is_guid(const char *reference)
{
  if (!reference || strncmp(reference, "guid:", 5) != 0 ||
      strlen(reference) != LDK_ASSET_REFERENCE_LENGTH)
    return false;
  for (u32 i = 5; i < LDK_ASSET_REFERENCE_LENGTH; ++i)
    if (!isxdigit((unsigned char)reference[i])) return false;
  return true;
}

bool ldk_asset_path_set(LDKAssetPath *out_path, const char *path)
{
  if (!out_path || (!ldk_package_path_is_valid(path) &&
                      !ldk_asset_reference_is_guid(path)))
  {
    return false;
  }

  size_t length = strlen(path);
  memcpy(out_path->buf, path, length + 1);
  out_path->length = length;
  return true;
}
