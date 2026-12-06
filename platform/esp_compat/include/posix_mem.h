// mros2-posix only: memory figures malloc statistics cannot see.
// Every task is a pthread with a default (8 MB virtual) stack, so the
// emulated esp_get_free_heap_size() misses thread stacks. The F3 apps append
// " threads=<n> rss_kb=<kB>" to their lines with POSIX_MEM_FMT/POSIX_MEM_ARGS.
#pragma once

#ifdef OS_POSIX
#include <cstdio>
#include <cstdlib>
#include <cstring>

inline int posix_proc_status(const char *key)
{
  FILE *f = std::fopen("/proc/self/status", "r");
  if (f == nullptr) return -1;
  char line[128];
  int value = -1;
  const size_t n = std::strlen(key);
  while (std::fgets(line, sizeof(line), f) != nullptr) {
    if (std::strncmp(line, key, n) == 0) { value = std::atoi(line + n); break; }
  }
  std::fclose(f);
  return value;
}
#define POSIX_MEM_FMT " threads=%d rss_kb=%d"
#define POSIX_MEM_ARGS , posix_proc_status("Threads:"), posix_proc_status("VmRSS:")
#else
#define POSIX_MEM_FMT ""
#define POSIX_MEM_ARGS
#endif
