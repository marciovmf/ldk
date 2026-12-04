#include "ldk_comet_internal.h"

#define X_IMPL_TIME
#include <stdx/stdx_time.h>

void show_usage()
{
  printf("usage\ncmg output_file <files>\n");
  printf("<files> is a list of C headers and sources\n");
  printf("Optional: --external-systems <native headers>\n");
}

int main(i32 argc, const char** argv)
{
  if (argc < 3)
  {
    show_usage();
    return 1;
  }

  u32 num_files = (u32)(argc - 2);
  const char** files = &argv[2];
  const char **external_files = NULL;
  u32 external_count = 0;
  for (u32 i = 0; i < num_files; ++i)
  {
    if (strcmp(files[i], "--external-systems") == 0)
    {
      external_files = files + i + 1u;
      external_count = num_files - i - 1u;
      num_files = i;
      break;
    }
  }
  XTimer timer;

  x_timer_start(&timer);
  bool success = ldk_meta_generate_header_with_external_systems(
      files, num_files, argv[1], external_files, external_count);
  XTime elapsed = x_timer_elapsed(&timer);
  double milliseconds = x_time_milliseconds(elapsed);

  if (success)
  {
    printf("Component/system metadata extraction finished in %f milliseconds\n", milliseconds);
    return 0;
  }

  fprintf(stderr, "Metadata extraction failed.\n");
  return 1;
}


