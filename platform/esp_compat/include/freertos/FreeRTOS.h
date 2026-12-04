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

/* The FreeRTOS types and macros used by the QoS workspaces. TickType_t,
 * pdMS_TO_TICKS, vTaskDelay and xTaskGetTickCount come from mros2's
 * freertos_conversion.h (1 tick = 1 ms, via CMSIS). */
#ifndef MROS2_POSIX_FREERTOS_H
#define MROS2_POSIX_FREERTOS_H

#include <stdint.h>

#include "cmsis_os2.h"
#include "freertos_conversion.h"
/* ESP-IDF pulls these in through FreeRTOS.h as well. */
#include "esp_err.h"
#include "esp_system.h"

typedef long BaseType_t;
typedef unsigned long UBaseType_t;

#define pdFALSE ((BaseType_t)0)
#define pdTRUE ((BaseType_t)1)
#define pdPASS pdTRUE
#define pdFAIL pdFALSE
#define portMAX_DELAY ((TickType_t)0xffffffffUL)
#define portTICK_PERIOD_MS ((TickType_t)1000 / configTICK_RATE_HZ)

/* Same values as the ESP-IDF FreeRTOS configuration. Priorities have no
   effect on POSIX threads here; they are only checked by the apps. */
#ifndef configMAX_PRIORITIES
#define configMAX_PRIORITIES 25
#endif
#ifndef tskIDLE_PRIORITY
#define tskIDLE_PRIORITY 0
#endif

#endif /* MROS2_POSIX_FREERTOS_H */
