/* Copyright (c) 2026 mROS-base
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "benchmark_cpu_idle.h"

#include <cstdio>
#include <cstring>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach/mach.h>
#endif

namespace {

uint32_t ticks_to_us(unsigned long long ticks, long ticks_per_second)
{
  if (ticks_per_second <= 0) {
    return 0;
  }
  return (uint32_t)((ticks * 1000000ULL) / (unsigned long long)ticks_per_second);
}

}  // namespace

#if defined(__linux__)

extern "C" bool benchmark_cpu_idle_us(int core, uint32_t *idle_us)
{
  if (core < 0 || idle_us == nullptr) {
    return false;
  }
  FILE *stat = std::fopen("/proc/stat", "r");
  if (stat == nullptr) {
    return false;
  }
  char wanted[16];
  std::snprintf(wanted, sizeof(wanted), "cpu%d", core);
  char line[256];
  bool found = false;
  while (std::fgets(line, sizeof(line), stat) != nullptr) {
    char name[16] = {};
    unsigned long long user = 0, nice = 0, system = 0, idle = 0, iowait = 0;
    if (std::sscanf(line, "%15s %llu %llu %llu %llu %llu", name, &user, &nice,
                    &system, &idle, &iowait) < 5) {
      continue;
    }
    if (std::strcmp(name, wanted) == 0) {
      *idle_us = ticks_to_us(idle + iowait, sysconf(_SC_CLK_TCK));
      found = true;
      break;
    }
  }
  std::fclose(stat);
  return found;
}

#elif defined(__APPLE__)

extern "C" bool benchmark_cpu_idle_us(int core, uint32_t *idle_us)
{
  if (core < 0 || idle_us == nullptr) {
    return false;
  }
  natural_t cpu_count = 0;
  processor_info_array_t info = nullptr;
  mach_msg_type_number_t info_count = 0;
  if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO,
                          &cpu_count, &info, &info_count) != KERN_SUCCESS) {
    return false;
  }
  bool found = false;
  if ((natural_t)core < cpu_count) {
    const processor_cpu_load_info_t load = (processor_cpu_load_info_t)info;
    *idle_us = ticks_to_us(load[core].cpu_ticks[CPU_STATE_IDLE],
                           sysconf(_SC_CLK_TCK));
    found = true;
  }
  vm_deallocate(mach_task_self(), (vm_address_t)info,
                info_count * sizeof(integer_t));
  return found;
}

#else

extern "C" bool benchmark_cpu_idle_us(int, uint32_t *)
{
  return false;
}

#endif
