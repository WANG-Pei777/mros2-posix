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

/* RMT (used only to switch off the board's RGB LED). Creating a channel
 * reports ESP_ERR_NOT_SUPPORTED, so the LED code is skipped. */
#ifndef MROS2_POSIX_DRIVER_RMT_TX_H
#define MROS2_POSIX_DRIVER_RMT_TX_H

#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct mros2_posix_rmt_channel *rmt_channel_handle_t;
typedef struct mros2_posix_rmt_encoder *rmt_encoder_handle_t;

typedef enum { RMT_CLK_SRC_DEFAULT = 0 } rmt_clock_source_t;

typedef struct {
  gpio_num_t gpio_num;
  rmt_clock_source_t clk_src;
  uint32_t resolution_hz;
  size_t mem_block_symbols;
  size_t trans_queue_depth;
} rmt_tx_channel_config_t;

typedef struct {
  int reserved;
} rmt_copy_encoder_config_t;

typedef struct {
  int loop_count;
} rmt_transmit_config_t;

typedef union {
  struct {
    uint16_t duration0 : 15;
    uint16_t level0 : 1;
    uint16_t duration1 : 15;
    uint16_t level1 : 1;
  };
  uint32_t val;
} rmt_symbol_word_t;

static inline esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t *config,
                                           rmt_channel_handle_t *ret_chan)
{
  (void)config;
  *ret_chan = NULL;
  return ESP_ERR_NOT_SUPPORTED;
}
static inline esp_err_t rmt_new_copy_encoder(const rmt_copy_encoder_config_t *config,
                                             rmt_encoder_handle_t *ret_encoder)
{
  (void)config;
  *ret_encoder = NULL;
  return ESP_ERR_NOT_SUPPORTED;
}
static inline esp_err_t rmt_enable(rmt_channel_handle_t channel) { (void)channel; return ESP_ERR_NOT_SUPPORTED; }
static inline esp_err_t rmt_disable(rmt_channel_handle_t channel) { (void)channel; return ESP_ERR_NOT_SUPPORTED; }
static inline esp_err_t rmt_del_channel(rmt_channel_handle_t channel) { (void)channel; return ESP_OK; }
static inline esp_err_t rmt_del_encoder(rmt_encoder_handle_t encoder) { (void)encoder; return ESP_OK; }
static inline esp_err_t rmt_transmit(rmt_channel_handle_t channel, rmt_encoder_handle_t encoder,
                                     const void *payload, size_t payload_bytes,
                                     const rmt_transmit_config_t *config)
{
  (void)channel;
  (void)encoder;
  (void)payload;
  (void)payload_bytes;
  (void)config;
  return ESP_ERR_NOT_SUPPORTED;
}
static inline esp_err_t rmt_tx_wait_all_done(rmt_channel_handle_t channel, int timeout_ms)
{
  (void)channel;
  (void)timeout_ms;
  return ESP_ERR_NOT_SUPPORTED;
}

#endif /* MROS2_POSIX_DRIVER_RMT_TX_H */
