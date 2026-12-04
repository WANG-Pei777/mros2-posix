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

/* GPIO calls are accepted and ignored: a Linux host has no on-board LED. */
#ifndef MROS2_POSIX_DRIVER_GPIO_H
#define MROS2_POSIX_DRIVER_GPIO_H

#include "esp_err.h"

typedef int gpio_num_t;
#define GPIO_NUM_48 48

typedef enum {
  GPIO_MODE_DISABLE = 0,
  GPIO_MODE_INPUT = 1,
  GPIO_MODE_OUTPUT = 2
} gpio_mode_t;

static inline esp_err_t gpio_reset_pin(gpio_num_t gpio_num) { (void)gpio_num; return ESP_OK; }
static inline esp_err_t gpio_set_direction(gpio_num_t gpio_num, gpio_mode_t mode)
{
  (void)gpio_num;
  (void)mode;
  return ESP_OK;
}
static inline esp_err_t gpio_set_level(gpio_num_t gpio_num, uint32_t level)
{
  (void)gpio_num;
  (void)level;
  return ESP_OK;
}

#endif /* MROS2_POSIX_DRIVER_GPIO_H */
