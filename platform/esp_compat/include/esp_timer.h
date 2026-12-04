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

/* esp_timer_get_time(): microseconds since start-up, from CLOCK_MONOTONIC. */
#ifndef MROS2_POSIX_ESP_TIMER_H
#define MROS2_POSIX_ESP_TIMER_H

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

int64_t esp_timer_get_time(void);

#ifdef __cplusplus
}
#endif

#endif /* MROS2_POSIX_ESP_TIMER_H */
