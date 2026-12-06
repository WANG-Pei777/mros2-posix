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

/* Implementation of the ESP-IDF compatibility layer (see include/). */

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>

#if defined(__APPLE__)
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

#include "esp_crc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#ifndef MROS2_POSIX_HEAP_BUDGET_BYTES
#define MROS2_POSIX_HEAP_BUDGET_BYTES (8u * 1024u * 1024u)
#endif

/* ---- time ---- */

static int64_t monotonic_us(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
}

static const int64_t start_us = monotonic_us();

extern "C" int64_t esp_timer_get_time(void)
{
  return monotonic_us() - start_us;
}

/* ---- heap ---- */

static size_t heap_in_use(void)
{
#if defined(__APPLE__)
  malloc_statistics_t stats;
  malloc_zone_statistics(nullptr, &stats);
  return stats.size_in_use;
#else
  struct mallinfo2 info = mallinfo2();
  return info.uordblks + info.hblkhd;
#endif
}

static std::atomic<uint32_t> minimum_free{MROS2_POSIX_HEAP_BUDGET_BYTES};

extern "C" uint32_t esp_get_free_heap_size(void)
{
  const size_t used = heap_in_use();
  const uint32_t free_bytes =
      used >= MROS2_POSIX_HEAP_BUDGET_BYTES
          ? 0
          : static_cast<uint32_t>(MROS2_POSIX_HEAP_BUDGET_BYTES - used);
  uint32_t seen = minimum_free.load();
  while (free_bytes < seen && !minimum_free.compare_exchange_weak(seen, free_bytes)) {
  }
  return free_bytes;
}

extern "C" uint32_t esp_get_minimum_free_heap_size(void)
{
  esp_get_free_heap_size();
  return minimum_free.load();
}

extern "C" void esp_restart(void)
{
  printf("esp_restart() called: exiting the process\n");
  fflush(stdout);
  exit(1);
}

extern "C" size_t heap_caps_get_free_size(uint32_t caps)
{
  (void)caps;
  return esp_get_free_heap_size();
}

extern "C" size_t heap_caps_get_minimum_free_size(uint32_t caps)
{
  (void)caps;
  return esp_get_minimum_free_heap_size();
}

extern "C" size_t heap_caps_get_largest_free_block(uint32_t caps)
{
  (void)caps;
  return esp_get_free_heap_size();
}

extern "C" bool heap_caps_check_integrity_all(bool print_errors)
{
  (void)print_errors;
  return true;
}

/* ---- log ---- */

static std::atomic<int> log_level{ESP_LOG_INFO};

extern "C" void esp_log_level_set(const char *tag, esp_log_level_t level)
{
  /* one level for every tag: the workspaces only switch all logs off */
  (void)tag;
  log_level.store(level);
}

extern "C" esp_log_level_t esp_log_level_get(const char *tag)
{
  (void)tag;
  return static_cast<esp_log_level_t>(log_level.load());
}

/* ---- crc ---- */

extern "C" uint32_t esp_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len)
{
  crc = ~crc;
  for (uint32_t i = 0; i < len; i++) {
    crc ^= buf[i];
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
  }
  return ~crc;
}

/* ---- tasks ---- */

extern "C" void vTaskSuspend(TaskHandle_t task)
{
  if (task != nullptr) {
    return;
  }
  fflush(stdout);
  for (;;) {
    pause();
  }
}

extern "C" UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task)
{
  (void)task;
  return 0;
}

/* xTaskCreate maps to a CMSIS thread like the rest of mros2-posix. The
 * stack depth is in bytes on ESP-IDF; FreeRTOS priorities are not mapped. */
extern "C" BaseType_t xTaskCreate(TaskFunction_t fn, const char *name,
                                  uint32_t stack_depth, void *arg,
                                  UBaseType_t priority, TaskHandle_t *handle)
{
  (void)priority;
  osThreadAttr_t attr = {};
  attr.name = name;
  attr.stack_size = stack_depth < PTHREAD_STACK_MIN ? PTHREAD_STACK_MIN : stack_depth;
  attr.priority = osPriorityNormal;
  osThreadId_t id = osThreadNew((osThreadFunc_t)fn, arg, &attr);
  if (handle != nullptr) {
    *handle = (TaskHandle_t)id;
  }
  return id != nullptr ? pdPASS : pdFAIL;
}

/* Only deleting the calling task (NULL) is supported: the thread exits. */
extern "C" void vTaskDelete(TaskHandle_t task)
{
  if (task != nullptr) {
    return;
  }
  pthread_exit(nullptr);
}

/* Fixed-rate wait on the CMSIS tick (1 ms on mros2-posix). */
extern "C" void vTaskDelayUntil(TickType_t *previous_wake, TickType_t increment)
{
  const TickType_t target = *previous_wake + increment;
  const TickType_t now = (TickType_t)osKernelGetTickCount();
  const int32_t remaining = (int32_t)(target - now);
  if (remaining > 0) {
    osDelay((uint32_t)remaining);
  }
  *previous_wake = target;
}

/* ---- semaphores ---- */

struct mros2_posix_semaphore {
  pthread_mutex_t mutex;
};

extern "C" SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
  auto *semaphore = static_cast<mros2_posix_semaphore *>(malloc(sizeof(mros2_posix_semaphore)));
  if (semaphore == nullptr) {
    return nullptr;
  }
  if (pthread_mutex_init(&semaphore->mutex, nullptr) != 0) {
    free(semaphore);
    return nullptr;
  }
  return semaphore;
}

extern "C" BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks_to_wait)
{
  if (semaphore == nullptr) {
    return pdFALSE;
  }
  if (ticks_to_wait == portMAX_DELAY) {
    return pthread_mutex_lock(&semaphore->mutex) == 0 ? pdTRUE : pdFALSE;
  }
  /* pthread_mutex_timedlock is missing on macOS: poll once per tick */
  for (TickType_t waited = 0;; waited++) {
    if (pthread_mutex_trylock(&semaphore->mutex) == 0) {
      return pdTRUE;
    }
    if (waited >= ticks_to_wait) {
      return pdFALSE;
    }
    usleep(1000u * portTICK_PERIOD_MS);
  }
}

extern "C" BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
  if (semaphore == nullptr) {
    return pdFALSE;
  }
  return pthread_mutex_unlock(&semaphore->mutex) == 0 ? pdTRUE : pdFALSE;
}

extern "C" void vSemaphoreDelete(SemaphoreHandle_t semaphore)
{
  if (semaphore == nullptr) {
    return;
  }
  pthread_mutex_destroy(&semaphore->mutex);
  free(semaphore);
}

/* ---- nvs: one file per key, <dir>/<namespace>.<key> ---- */

static std::mutex nvs_mutex;
static std::map<nvs_handle_t, std::string> nvs_namespaces;
static nvs_handle_t nvs_next_handle = 1;

static std::string nvs_dir(void)
{
  const char *dir = getenv("MROS2_POSIX_NVS_DIR");
  return (dir != nullptr && dir[0] != '\0') ? dir : "nvs";
}

static bool nvs_valid_name(const char *name)
{
  if (name == nullptr || name[0] == '\0' || strlen(name) > 15) {
    return false;
  }
  for (const char *p = name; *p != '\0'; p++) {
    const char c = *p;
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
      return false;
    }
  }
  return true;
}

static bool nvs_path(nvs_handle_t handle, const char *key, std::string &out)
{
  if (!nvs_valid_name(key)) {
    return false;
  }
  std::lock_guard<std::mutex> lock(nvs_mutex);
  auto it = nvs_namespaces.find(handle);
  if (it == nvs_namespaces.end()) {
    return false;
  }
  out = nvs_dir() + "/" + it->second + "." + key;
  return true;
}

extern "C" esp_err_t nvs_flash_init(void)
{
  const std::string dir = nvs_dir();
  if (mkdir(dir.c_str(), 0755) != 0 && errno != EEXIST) {
    fprintf(stderr, "nvs_flash_init: cannot create %s: %s\n", dir.c_str(), strerror(errno));
    return ESP_FAIL;
  }
  return ESP_OK;
}

extern "C" esp_err_t nvs_flash_erase(void)
{
  const std::string dir = nvs_dir();
  DIR *handle = opendir(dir.c_str());
  if (handle == nullptr) {
    return errno == ENOENT ? ESP_OK : ESP_FAIL;
  }
  esp_err_t result = ESP_OK;
  for (struct dirent *entry = readdir(handle); entry != nullptr; entry = readdir(handle)) {
    if (entry->d_name[0] == '.') {
      continue;
    }
    const std::string path = dir + "/" + entry->d_name;
    if (unlink(path.c_str()) != 0) {
      result = ESP_FAIL;
    }
  }
  closedir(handle);
  return result;
}

extern "C" esp_err_t nvs_open(const char *name_space, nvs_open_mode_t open_mode,
                              nvs_handle_t *out_handle)
{
  (void)open_mode;
  if (!nvs_valid_name(name_space) || out_handle == nullptr) {
    return ESP_ERR_INVALID_ARG;
  }
  std::lock_guard<std::mutex> lock(nvs_mutex);
  *out_handle = nvs_next_handle++;
  nvs_namespaces[*out_handle] = name_space;
  return ESP_OK;
}

extern "C" esp_err_t nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *out_value)
{
  std::string path;
  if (out_value == nullptr || !nvs_path(handle, key, path)) {
    return ESP_ERR_INVALID_ARG;
  }
  FILE *file = fopen(path.c_str(), "r");
  if (file == nullptr) {
    return ESP_ERR_NVS_NOT_FOUND;
  }
  unsigned long value = 0;
  const int read = fscanf(file, "%lu", &value);
  fclose(file);
  if (read != 1) {
    return ESP_FAIL;
  }
  *out_value = static_cast<uint32_t>(value);
  return ESP_OK;
}

extern "C" esp_err_t nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value)
{
  std::string path;
  if (!nvs_path(handle, key, path)) {
    return ESP_ERR_INVALID_ARG;
  }
  const std::string tmp = path + ".tmp";
  FILE *file = fopen(tmp.c_str(), "w");
  if (file == nullptr) {
    return ESP_FAIL;
  }
  const bool ok = fprintf(file, "%lu\n", static_cast<unsigned long>(value)) > 0;
  if (fclose(file) != 0 || !ok || rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return ESP_FAIL;
  }
  return ESP_OK;
}

extern "C" esp_err_t nvs_commit(nvs_handle_t handle)
{
  /* nvs_set_u32 already wrote the file */
  std::lock_guard<std::mutex> lock(nvs_mutex);
  return nvs_namespaces.count(handle) != 0 ? ESP_OK : ESP_ERR_INVALID_ARG;
}

extern "C" void nvs_close(nvs_handle_t handle)
{
  std::lock_guard<std::mutex> lock(nvs_mutex);
  nvs_namespaces.erase(handle);
}

/* ---- entry point: run app_main() as an ESP32 does, then keep running ---- */

#ifndef MROS2_POSIX_ESP_COMPAT_NO_MAIN
extern "C" void app_main(void);

int main(int argc, char *argv[])
{
  (void)argc;
  (void)argv;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  app_main();
  vTaskSuspend(nullptr);
  return 0;
}
#endif
