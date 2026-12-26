#include "../ldk_project_cmake_cache.h"
#include <stdlib.h>

static int check(const char *text, const char *generator,
    const char *platform, bool expected)
{
  FILE *cache = tmpfile();
  if (!cache) return 1;
  if (fputs(text, cache) == EOF || fflush(cache) != 0)
  {
    fclose(cache);
    return 1;
  }
  rewind(cache);
  bool actual = ldki_project_cmake_cache_mismatch(cache, generator, platform);
  fclose(cache);
  if (actual != expected)
  {
    fprintf(stderr, "Unexpected cache match for '%s', platform '%s'\n%s\n",
        generator, platform, text);
    return 1;
  }
  return 0;
}

static int check_configure(const char *text, const char *generator,
    const char *platform, const char *config, const char *abi, bool expected)
{
  FILE *cache = tmpfile();
  if (!cache) return 1;
  fputs(text, cache);
  fflush(cache);
  bool actual = ldki_project_cmake_cache_requires_configure(cache, generator,
      platform, config, abi);
  fclose(cache);
  return actual != expected;
}

int main(void)
{
  const char *vs22 =
      "// Generator used for this build\n"
      "CMAKE_GENERATOR:INTERNAL=Visual Studio 17 2022\r\n"
      "CMAKE_GENERATOR_PLATFORM:INTERNAL=x64\r\n"
      "CMAKE_GENERATOR_INSTANCE:INTERNAL=C:/Visual Studio/2022\r\n";
  const char *ninja =
      "CMAKE_GENERATOR:INTERNAL=Ninja\n"
      "CMAKE_GENERATOR_PLATFORM:INTERNAL=\n";
  const char *vs_default =
      "CMAKE_GENERATOR:INTERNAL=Visual Studio 18 2026\n"
      "CMAKE_GENERATOR_PLATFORM:INTERNAL=\n";
  if (ldki_project_cmake_cache_mismatch(NULL, "Ninja", "")) return 1;
  if (check(vs22, "Visual Studio 18 2026", "x64", true) ||
      check(vs22, "Visual Studio 17 2022", "x64", false) ||
      check(vs22, "Visual Studio 17 2022", "ARM64", true) ||
      check(vs22, "Visual Studio 17 2022", "", true) ||
      check(vs22, "Ninja", "", true) ||
      check(ninja, "Ninja", "", false) ||
      check(ninja, "Ninja Multi-Config", "", true) ||
      check(ninja, "Visual Studio 18 2026", "", true) ||
      check(vs_default, "Visual Studio 18 2026", "", false) ||
      check(vs_default, "Visual Studio 18 2026", "x64", true) ||
      check("", "Ninja", "", false) ||
      check("CMAKE_GENERATOR_PLATFORM:INTERNAL=x64\n", "Ninja", "", false) ||
      check("COMMENT:STRING=CMAKE_GENERATOR:INTERNAL=Other\n"
            "CMAKE_GENERATOR:INTERNAL=Ninja", "Ninja", "", false))
    return 1;
  /* A long unrelated cache value cannot be confused with a generator row. */
  char long_value[1400];
  memset(long_value, 'x', sizeof(long_value));
  const char *tail = "CMAKE_GENERATOR:INTERNAL=Other\n"
                     "CMAKE_GENERATOR:INTERNAL=Ninja\n";
  strcpy(long_value + 1023, tail);
  if (check(long_value, "Ninja", "", false)) return 1;
  const char *configured =
      "CMAKE_GENERATOR:INTERNAL=Visual Studio 17 2022\r\n"
      "CMAKE_GENERATOR_PLATFORM:INTERNAL=x64\r\n"
      "OPTION_LDK_PROJECT_BUILD_CONFIG:UNINITIALIZED=RelWithDebInfo\n"
      "OPTION_LDK_EXPECTED_GAME_ABI:UNINITIALIZED=29\n";
  if (check_configure(configured, "Visual Studio 17 2022", "x64", "RelWithDebInfo", "29", false) ||
      check_configure(configured, "Visual Studio 18 2026", "x64", "RelWithDebInfo", "29", true) ||
      check_configure(configured, "Visual Studio 17 2022", "ARM64", "RelWithDebInfo", "29", true) ||
      check_configure(configured, "Visual Studio 17 2022", "x64", "Debug", "29", true) ||
      check_configure(configured, "Visual Studio 17 2022", "x64", "RelWithDebInfo", "30", true) ||
      check_configure("", "Ninja", "", "Release", NULL, true) ||
      check_configure(ninja, "Ninja", "", "Release", NULL, false)) return 1;
  puts("CMake generator/platform cache checks passed.");
  return 0;
}
