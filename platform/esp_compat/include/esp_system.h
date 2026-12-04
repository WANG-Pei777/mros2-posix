/* ESP-IDF compatibility layer for mros2-posix
 * Copyright (c) 2026 mROS-base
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

/* Heap figures in the ESP-IDF form.
 *
 * Linux has no fixed heap, so "free" is a notional budget
 * (MROS2_POSIX_HEAP_BUDGET_BYTES, default 8 MiB) minus the bytes the
 * process has allocated with malloc. Differences between two readings
 * (for example the cost of creating an endpoint) are real; the absolute
 * value is not comparable with an ESP32.
 */
#ifndef MROS2_POSIX_ESP_SYSTEM_H
#define MROS2_POSIX_ESP_SYSTEM_H

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

uint32_t esp_get_free_heap_size(void);
uint32_t esp_get_minimum_free_heap_size(void);
void esp_restart(void);

#ifdef __cplusplus
}
#endif

#endif /* MROS2_POSIX_ESP_SYSTEM_H */
