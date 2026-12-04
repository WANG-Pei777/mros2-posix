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

#pragma once

/*
 * Per-core idle time for the benchmark telemetry on POSIX hosts.
 *
 * On ESP32 the telemetry reads the run-time counter of each core's FreeRTOS
 * idle task. Here the kernel's per-CPU idle time is used instead
 * (/proc/stat on Linux, host_processor_info on macOS). Its resolution is one
 * kernel tick (USER_HZ, usually 10 ms), so a 100 ms interval has about 10 %
 * quantisation error; use longer windows when the busy figure matters.
 * The counter wraps like the ESP32 one (uint32 microseconds).
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns false when the core does not exist or cannot be read. */
bool benchmark_cpu_idle_us(int core, uint32_t *idle_us);

#ifdef __cplusplus
}
#endif
