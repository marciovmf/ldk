#ifndef LDKI_PROJECT_CMAKE_CACHE_H
#define LDKI_PROJECT_CMAKE_CACHE_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* CMake's cache is not an INI file: entries use NAME:TYPE=VALUE.
 * Only use confirmed generator/platform mismatches to request --fresh.
 * A missing or unreadable cache is left to ordinary CMake configuration. */
static inline bool ldki_project_cmake_cache_mismatch(FILE *cache,
    const char *generator, const char *platform)
{
  if (!cache || !generator || !generator[0]) return false;
  char line[1024];
  bool generator_mismatch = false, platform_mismatch = false;
  bool generator_found = false;
  while (fgets(line, sizeof(line), cache))
  {
    size_t length = strlen(line);
    if (length && line[length - 1] != '\n' && !feof(cache))
    {
      /* Ignore overlong entries, including their continuation chunks. */
      int ch;
      do { ch = fgetc(cache); } while (ch != '\n' && ch != EOF);
      continue;
    }
    while (length && (line[length - 1] == '\r' || line[length - 1] == '\n'))
      line[--length] = 0;
    char *type = strchr(line, ':');
    char *value = type ? strchr(type + 1, '=') : NULL;
    if (!value) continue;
    *type = 0;
    ++value;
    if (!strcmp(line, "CMAKE_GENERATOR"))
    {
      generator_found = value[0] != 0;
      generator_mismatch = generator_found && strcmp(value, generator) != 0;
    }
    else if (!strcmp(line, "CMAKE_GENERATOR_PLATFORM"))
    {
      platform_mismatch = strcmp(value, platform ? platform : "") != 0;
    }
  }
  return !ferror(cache) && generator_found &&
      (generator_mismatch || platform_mismatch);
}

/* Read one cache entry without treating comments or partial lines as keys. */
static inline bool ldki_project_cmake_cache_get(FILE *cache, const char *key,
    char *out, size_t capacity)
{
  char line[4096];
  if (!cache || !capacity) return false;
  rewind(cache);
  while (fgets(line, sizeof(line), cache))
  {
    size_t n = strlen(line);
    if (n && line[n - 1] != '\n' && !feof(cache))
    {
      int ch;
      do { ch = fgetc(cache); } while (ch != '\n' && ch != EOF);
      continue;
    }
    while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
    char *type = strchr(line, ':');
    char *value = type ? strchr(type + 1, '=') : NULL;
    if (!value) continue;
    *type = 0;
    if (strcmp(line, key)) continue;
    ++value;
    if (strlen(value) >= capacity) return false;
    memcpy(out, value, strlen(value) + 1);
    return true;
  }
  return false;
}

static inline bool ldki_project_cmake_cache_requires_configure(FILE *cache,
    const char *generator, const char *platform, const char *config,
    const char *abi)
{
  char value[256];
  if (!ldki_project_cmake_cache_get(cache, "CMAKE_GENERATOR", value, sizeof(value)) || !value[0])
    return true;
  rewind(cache);
  if (ldki_project_cmake_cache_mismatch(cache, generator, platform)) return true;
  if (ldki_project_cmake_cache_get(cache, "OPTION_LDK_PROJECT_BUILD_CONFIG", value, sizeof(value)) &&
      strcmp(value, config)) return true;
  if (abi && ldki_project_cmake_cache_get(cache, "OPTION_LDK_EXPECTED_GAME_ABI", value, sizeof(value)) &&
      strcmp(value, abi)) return true;
  return false;
}

#endif
