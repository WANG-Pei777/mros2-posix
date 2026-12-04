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

/* Task calls used by the QoS workspaces. */
#ifndef MROS2_POSIX_FREERTOS_TASK_H
#define MROS2_POSIX_FREERTOS_TASK_H

#include "freertos/FreeRTOS.h"

typedef void *TaskHandle_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Only suspending the calling task (NULL) is supported: it blocks forever,
 * as an ESP32 app does after its measurement. Other handles are ignored. */
void vTaskSuspend(TaskHandle_t task);
/* Linux threads have no fixed stack watermark to report. */
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task);

#ifdef __cplusplus
}
#endif

#endif /* MROS2_POSIX_FREERTOS_TASK_H */
