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

/* ESP_LOGx print to stdout; esp_log_level_set() sets a process-wide level. */
#ifndef MROS2_POSIX_ESP_LOG_H
#define MROS2_POSIX_ESP_LOG_H

#include <stdio.h>

typedef enum {
  ESP_LOG_NONE,
  ESP_LOG_ERROR,
  ESP_LOG_WARN,
  ESP_LOG_INFO,
  ESP_LOG_DEBUG,
  ESP_LOG_VERBOSE
} esp_log_level_t;

#ifdef __cplusplus
extern "C" {
#endif

void esp_log_level_set(const char *tag, esp_log_level_t level);
esp_log_level_t esp_log_level_get(const char *tag);

#ifdef __cplusplus
}
#endif

#define MROS2_POSIX_ESP_LOG(level, letter, tag, format, ...)              \
  do {                                                                    \
    if (esp_log_level_get(tag) >= (level)) {                              \
      printf(letter " (%s) " format "\n", tag, ##__VA_ARGS__);            \
    }                                                                     \
  } while (0)

#define ESP_LOGE(tag, format, ...) MROS2_POSIX_ESP_LOG(ESP_LOG_ERROR, "E", tag, format, ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) MROS2_POSIX_ESP_LOG(ESP_LOG_WARN, "W", tag, format, ##__VA_ARGS__)
#define ESP_LOGI(tag, format, ...) MROS2_POSIX_ESP_LOG(ESP_LOG_INFO, "I", tag, format, ##__VA_ARGS__)
#define ESP_LOGD(tag, format, ...) MROS2_POSIX_ESP_LOG(ESP_LOG_DEBUG, "D", tag, format, ##__VA_ARGS__)
#define ESP_LOGV(tag, format, ...) MROS2_POSIX_ESP_LOG(ESP_LOG_VERBOSE, "V", tag, format, ##__VA_ARGS__)

#endif /* MROS2_POSIX_ESP_LOG_H */
