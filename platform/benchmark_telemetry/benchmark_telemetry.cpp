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

/*
 * POSIX implementation of the mros2-esp32 benchmark telemetry.
 *
 * The API, the 100 ms sampling schedule and the text records are the same as
 * on ESP32, so the host parsers read both. What each field means here:
 *  - idle0_us / idle1_us: kernel idle time of CPU 0 and 1 (benchmark_cpu_idle.h),
 *    tick resolution, not FreeRTOS idle-task run time.
 *  - free_* / min_*: the esp_compat heap budget (esp_system.h); only
 *    differences between samples are meaningful. largest_internal = free.
 *  - alloc_failures: always 0 (there is no allocation-failure hook).
 *  - BENCH_TASK: threads of this process from /proc/self/task (Linux only);
 *    runtime_us = utime + stime, stack_hwm_bytes = 0, core_affinity = the CPU
 *    the thread last ran on, state = the /proc state letter.
 *  - marker GPIO: not driven; marker_pre_us/post_us are still recorded.
 */

#include "benchmark_telemetry.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <inttypes.h>
#include <thread>
#include <unistd.h>

#include "benchmark_cpu_idle.h"
#include "benchmark_telemetry_math.h"
#include "esp_crc.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace {

constexpr uint32_t kMaximumBoundaryLatenessUs =
    BENCHMARK_TELEMETRY_PERIOD_MS * 1000U;
constexpr size_t kRecordBufferBytes = 768;
constexpr int kMaximumConfiguredPriority = 25;

static_assert(BENCHMARK_TELEMETRY_WINDOW_MS / BENCHMARK_TELEMETRY_PERIOD_MS ==
                  BENCHMARK_TELEMETRY_INTERVAL_COUNT,
              "telemetry interval count must cover the complete window");

benchmark_telemetry_config_t g_config = {};
benchmark_telemetry_result_t g_result = {};
std::atomic<uint32_t> g_state{BENCHMARK_TELEMETRY_UNINITIALIZED};
std::atomic<bool> g_start_requested{false};

bool valid_config(const benchmark_telemetry_config_t &config)
{
  return config.marker_gpio >= 0 &&
         (config.telemetry_task_core == 0 || config.telemetry_task_core == 1) &&
         config.telemetry_task_priority > 0 &&
         config.telemetry_task_priority < (uint32_t)kMaximumConfiguredPriority;
}

void read_idle(int core, int64_t &capture_us, uint32_t &idle_us,
               uint32_t &fault_flags)
{
  capture_us = esp_timer_get_time();
  if (!benchmark_cpu_idle_us(core, &idle_us)) {
    idle_us = 0;
    fault_flags |= BENCHMARK_TELEMETRY_FAULT_CORE_SAMPLE_TIMEOUT;
  }
}

benchmark_telemetry_snapshot_t capture_snapshot(int64_t target_time_us)
{
  benchmark_telemetry_snapshot_t snapshot = {};
  snapshot.capture_begin_us = esp_timer_get_time();
  read_idle(0, snapshot.idle_core0_capture_us, snapshot.idle_core0_us,
            snapshot.fault_flags);
  read_idle(1, snapshot.idle_core1_capture_us, snapshot.idle_core1_us,
            snapshot.fault_flags);

  const uint32_t free_bytes = esp_get_free_heap_size();
  const uint32_t minimum_bytes = esp_get_minimum_free_heap_size();
  snapshot.free_internal_heap_bytes = free_bytes;
  snapshot.free_total_heap_bytes = free_bytes;
  snapshot.minimum_internal_heap_bytes = minimum_bytes;
  snapshot.minimum_total_heap_bytes = minimum_bytes;
  snapshot.largest_internal_block_bytes = free_bytes;
  snapshot.allocation_failure_count = 0;
  snapshot.board_time_us = esp_timer_get_time();

  if (target_time_us != 0) {
    const int64_t lateness = snapshot.board_time_us - target_time_us;
    if (lateness > INT32_MAX) {
      snapshot.boundary_lateness_us = INT32_MAX;
    } else if (lateness < INT32_MIN) {
      snapshot.boundary_lateness_us = INT32_MIN;
    } else {
      snapshot.boundary_lateness_us = (int32_t)lateness;
    }
  }
  return snapshot;
}

void calculate_cpu(benchmark_telemetry_snapshot_t &current,
                   const benchmark_telemetry_snapshot_t &previous)
{
  if (current.board_time_us <= previous.board_time_us ||
      current.idle_core0_capture_us <= previous.idle_core0_capture_us ||
      current.idle_core1_capture_us <= previous.idle_core1_capture_us) {
    current.fault_flags |= BENCHMARK_TELEMETRY_FAULT_TIMER_REGRESSION;
    return;
  }

  const uint64_t core0_wall_delta_us = (uint64_t)(
      current.idle_core0_capture_us - previous.idle_core0_capture_us);
  const uint64_t core1_wall_delta_us = (uint64_t)(
      current.idle_core1_capture_us - previous.idle_core1_capture_us);
  uint32_t core0_ppm = 0;
  uint32_t core1_ppm = 0;
  const bool core0_valid = benchmark_telemetry_cpu_busy_ppm(
      core0_wall_delta_us, previous.idle_core0_us, current.idle_core0_us,
      &core0_ppm);
  const bool core1_valid = benchmark_telemetry_cpu_busy_ppm(
      core1_wall_delta_us, previous.idle_core1_us, current.idle_core1_us,
      &core1_ppm);
  if (!core0_valid || !core1_valid) {
    current.fault_flags |= BENCHMARK_TELEMETRY_FAULT_IDLE_DELTA;
    return;
  }

  current.busy_core0_ppm = core0_ppm;
  current.busy_core1_ppm = core1_ppm;
}

void copy_token_task_name(char *destination,
                          size_t destination_size,
                          const char *source)
{
  size_t index = 0;
  for (; index + 1 < destination_size && source[index] != '\0' &&
         source[index] != '\n';
       ++index) {
    const char value = source[index];
    const bool valid = (value >= 'a' && value <= 'z') ||
                       (value >= 'A' && value <= 'Z') ||
                       (value >= '0' && value <= '9') || value == '_' ||
                       value == '-' || value == '.';
    destination[index] = valid ? value : '_';
  }
  destination[index] = '\0';
}

void set_marker(int64_t &pre_us, int64_t &post_us)
{
  pre_us = esp_timer_get_time();
  post_us = esp_timer_get_time();
}

#if defined(__linux__)
/* Reads one /proc/self/task/<tid>/stat line into a task record. */
bool read_task_record(const char *tid, uint32_t index,
                      benchmark_telemetry_task_record_t &record)
{
  char path[64];
  std::snprintf(path, sizeof(path), "/proc/self/task/%s/stat", tid);
  FILE *file = std::fopen(path, "r");
  if (file == nullptr) {
    return false;
  }
  char line[1024] = {};
  const bool read = std::fgets(line, sizeof(line), file) != nullptr;
  std::fclose(file);
  if (!read) {
    return false;
  }
  /* The command name is in parentheses and may contain spaces. */
  const char *open = std::strchr(line, '(');
  const char *close = std::strrchr(line, ')');
  if (open == nullptr || close == nullptr || close < open) {
    return false;
  }
  char name[BENCHMARK_TELEMETRY_TASK_NAME_BYTES] = {};
  const size_t name_length = (size_t)(close - open - 1);
  std::memcpy(name, open + 1,
              name_length < sizeof(name) - 1 ? name_length : sizeof(name) - 1);

  char state = '?';
  unsigned long long utime = 0, stime = 0;
  long priority = 0;
  int processor = -1;
  /* Fields after the name: 3 state ... 14 utime 15 stime ... 18 priority
     ... 39 processor. */
  const int parsed = std::sscanf(
      close + 2,
      "%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %ld "
      "%*d %*d %*d %*u %*u %*d %*u %*u %*u %*u %*u %*u %*u %*u %*u %*u %*u "
      "%*u %*u %*d %d",
      &state, &utime, &stime, &priority, &processor);
  if (parsed < 4) {
    return false;
  }
  const long ticks_per_second = sysconf(_SC_CLK_TCK);
  copy_token_task_name(record.name, sizeof(record.name), name);
  record.task_number = index;
  record.runtime_counter_us =
      ticks_per_second > 0
          ? (uint32_t)(((utime + stime) * 1000000ULL) /
                       (unsigned long long)ticks_per_second)
          : 0;
  record.stack_high_watermark_bytes = 0;
  record.current_priority = (uint32_t)priority;
  record.core_affinity = parsed >= 5 ? processor : -1;
  record.state = (uint32_t)(unsigned char)state;
  return true;
}

void collect_task_records()
{
  DIR *dir = opendir("/proc/self/task");
  if (dir == nullptr) {
    g_result.fault_flags |= BENCHMARK_TELEMETRY_FAULT_TASK_LIST_TRUNCATED;
    return;
  }
  uint32_t seen = 0;
  uint32_t count = 0;
  while (struct dirent *entry = readdir(dir)) {
    if (entry->d_name[0] == '.') {
      continue;
    }
    ++seen;
    if (count >= BENCHMARK_TELEMETRY_MAX_TASKS) {
      continue;
    }
    if (read_task_record(entry->d_name, count, g_result.tasks[count])) {
      ++count;
    } else {
      g_result.fault_flags |= BENCHMARK_TELEMETRY_FAULT_TASK_LIST_CHANGED;
    }
  }
  closedir(dir);
  g_result.task_count_before_snapshot = seen;
  g_result.task_count = count;
  if (seen > BENCHMARK_TELEMETRY_MAX_TASKS) {
    g_result.fault_flags |= BENCHMARK_TELEMETRY_FAULT_TASK_LIST_TRUNCATED;
  }
}
#else
void collect_task_records()
{
  /* No per-thread accounting without /proc: report an empty task list. */
  g_result.task_count_before_snapshot = 0;
  g_result.task_count = 0;
}
#endif

void sleep_until(const struct timespec &deadline)
{
#if defined(__linux__)
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr) ==
         EINTR) {
  }
#else
  for (;;) {
    struct timespec now = {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const int64_t remaining_ns =
        (int64_t)(deadline.tv_sec - now.tv_sec) * 1000000000LL +
        (deadline.tv_nsec - now.tv_nsec);
    if (remaining_ns <= 0) {
      return;
    }
    struct timespec pause = {(time_t)(remaining_ns / 1000000000LL),
                             (long)(remaining_ns % 1000000000LL)};
    nanosleep(&pause, nullptr);
  }
#endif
}

void add_period(struct timespec &time)
{
  time.tv_nsec += (long)BENCHMARK_TELEMETRY_PERIOD_MS * 1000000L;
  while (time.tv_nsec >= 1000000000L) {
    time.tv_nsec -= 1000000000L;
    ++time.tv_sec;
  }
}

void run_window()
{
  set_marker(g_result.marker_start_pre_us, g_result.marker_start_post_us);
  g_result.window_start = capture_snapshot(0);
  g_state.store(BENCHMARK_TELEMETRY_ACTIVE, std::memory_order_release);

  const int64_t period_us = (int64_t)BENCHMARK_TELEMETRY_PERIOD_MS * 1000;
  const int64_t first_target_us = g_result.window_start.board_time_us + period_us;
  struct timespec wake = {};
  clock_gettime(CLOCK_MONOTONIC, &wake);
  benchmark_telemetry_snapshot_t previous = g_result.window_start;

  for (uint32_t i = 0; i < BENCHMARK_TELEMETRY_INTERVAL_COUNT; ++i) {
    add_period(wake);
    sleep_until(wake);
    const int64_t target_us = first_target_us + (int64_t)i * period_us;
    benchmark_telemetry_snapshot_t &sample = g_result.intervals[i];
    sample = capture_snapshot(target_us);
    calculate_cpu(sample, previous);
    if (sample.boundary_lateness_us >= (int32_t)kMaximumBoundaryLatenessUs) {
      sample.fault_flags |= BENCHMARK_TELEMETRY_FAULT_MISSED_INTERVAL;
      ++g_result.missed_interval_count;
    }
    g_result.fault_flags |= sample.fault_flags;
    previous = sample;
  }

  set_marker(g_result.marker_end_pre_us, g_result.marker_end_post_us);
  g_result.window_end = capture_snapshot(0);
  calculate_cpu(g_result.window_end, previous);
  g_result.fault_flags |= g_result.window_end.fault_flags;
  collect_task_records();
  g_result.allocation_failure_count = 0;
  g_result.first_allocation_failure_present = false;

  g_state.store(BENCHMARK_TELEMETRY_COMPLETE, std::memory_order_release);
}

void telemetry_thread()
{
  while (!g_start_requested.load(std::memory_order_acquire)) {
    usleep(1000);
  }
  run_window();
}

esp_err_t wait_for_state(uint32_t timeout_ms, bool until_complete)
{
  const int64_t deadline_us =
      esp_timer_get_time() + (int64_t)timeout_ms * 1000;
  for (;;) {
    const benchmark_telemetry_state_t state =
        (benchmark_telemetry_state_t)g_state.load(std::memory_order_acquire);
    if (state == BENCHMARK_TELEMETRY_COMPLETE ||
        (!until_complete && state == BENCHMARK_TELEMETRY_ACTIVE)) {
      return ESP_OK;
    }
    const bool running = state == BENCHMARK_TELEMETRY_STARTING ||
                         (until_complete && state == BENCHMARK_TELEMETRY_ACTIVE);
    if (!running) {
      return ESP_ERR_INVALID_STATE;
    }
    if (esp_timer_get_time() >= deadline_us) {
      return ESP_ERR_TIMEOUT;
    }
    usleep(1000);
  }
}

bool valid_run_token(const char *run_token)
{
  if (run_token == nullptr) {
    return false;
  }
  const size_t length = std::strlen(run_token);
  if (length == 0 || length > 64) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    const char c = run_token[i];
    const bool valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                       c == '.';
    if (!valid) {
      return false;
    }
  }
  return true;
}

bool emit_record(benchmark_telemetry_stream_state_t &stream,
                 benchmark_telemetry_record_sink_t sink,
                 void *sink_context,
                 const char *record,
                 int length)
{
  if (length < 0 || (size_t)length >= kRecordBufferBytes) {
    return false;
  }
  if (!sink(record, (size_t)length, sink_context)) {
    return false;
  }
  stream.crc32 = esp_crc32_le(
      stream.crc32, reinterpret_cast<const uint8_t *>(record), (uint32_t)length);
  static const uint8_t newline = '\n';
  stream.crc32 = esp_crc32_le(stream.crc32, &newline, 1);
  ++stream.next_record_seq;
  ++stream.record_count;
  return true;
}

int format_snapshot(char *buffer,
                    const char *family,
                    const char *run_token,
                    uint32_t record_seq,
                    int32_t index,
                    const benchmark_telemetry_snapshot_t &snapshot)
{
  return std::snprintf(
      buffer, kRecordBufferBytes,
      "%s schema=%u run_token=%s record_seq=%" PRIu32 " index=%" PRId32 " "
      "capture_begin_us=%" PRId64 " board_time_us=%" PRId64
      " idle0_capture_us=%" PRId64 " idle1_capture_us=%" PRId64
      " idle0_us=%" PRIu32 " idle1_us=%" PRIu32
      " busy0_ppm=%" PRIu32 " busy1_ppm=%" PRIu32
      " free_internal=%" PRIu32 " free_total=%" PRIu32
      " min_internal=%" PRIu32 " min_total=%" PRIu32
      " largest_internal=%" PRIu32 " alloc_failures=%" PRIu32
      " lateness_us=%" PRId32 " fault_flags=0x%08" PRIx32,
      family, BENCHMARK_TELEMETRY_SCHEMA_VERSION, run_token, record_seq,
      index, snapshot.capture_begin_us, snapshot.board_time_us,
      snapshot.idle_core0_capture_us, snapshot.idle_core1_capture_us,
      snapshot.idle_core0_us,
      snapshot.idle_core1_us, snapshot.busy_core0_ppm,
      snapshot.busy_core1_ppm, snapshot.free_internal_heap_bytes,
      snapshot.free_total_heap_bytes, snapshot.minimum_internal_heap_bytes,
      snapshot.minimum_total_heap_bytes, snapshot.largest_internal_block_bytes,
      snapshot.allocation_failure_count, snapshot.boundary_lateness_us,
      snapshot.fault_flags);
}

int format_window_snapshot(char *buffer,
                           const char *family,
                           const char *run_token,
                           uint32_t record_seq,
                           uint32_t marker_state,
                           int64_t marker_pre_us,
                           int64_t marker_post_us,
                           const benchmark_telemetry_snapshot_t &snapshot)
{
  return std::snprintf(
      buffer, kRecordBufferBytes,
      "%s schema=%u run_token=%s record_seq=%" PRIu32
      " marker_state=%" PRIu32 " marker_pre_us=%" PRId64
      " marker_post_us=%" PRId64 " capture_begin_us=%" PRId64
      " board_time_us=%" PRId64 " idle0_capture_us=%" PRId64
      " idle1_capture_us=%" PRId64 " idle0_us=%" PRIu32
      " idle1_us=%" PRIu32 " busy0_ppm=%" PRIu32
      " busy1_ppm=%" PRIu32 " free_internal=%" PRIu32
      " free_total=%" PRIu32 " min_internal=%" PRIu32
      " min_total=%" PRIu32 " largest_internal=%" PRIu32
      " alloc_failures=%" PRIu32 " fault_flags=0x%08" PRIx32,
      family, BENCHMARK_TELEMETRY_SCHEMA_VERSION, run_token, record_seq,
      marker_state, marker_pre_us, marker_post_us, snapshot.capture_begin_us,
      snapshot.board_time_us,
      snapshot.idle_core0_capture_us, snapshot.idle_core1_capture_us,
      snapshot.idle_core0_us, snapshot.idle_core1_us,
      snapshot.busy_core0_ppm, snapshot.busy_core1_ppm,
      snapshot.free_internal_heap_bytes, snapshot.free_total_heap_bytes,
      snapshot.minimum_internal_heap_bytes, snapshot.minimum_total_heap_bytes,
      snapshot.largest_internal_block_bytes,
      snapshot.allocation_failure_count, snapshot.fault_flags);
}

}  // namespace

extern "C" esp_err_t benchmark_telemetry_init(
    const benchmark_telemetry_config_t *config)
{
  if (config == nullptr || !valid_config(*config)) {
    return ESP_ERR_INVALID_ARG;
  }
  uint32_t expected = BENCHMARK_TELEMETRY_UNINITIALIZED;
  if (!g_state.compare_exchange_strong(expected, BENCHMARK_TELEMETRY_READY)) {
    return ESP_ERR_INVALID_STATE;
  }
  uint32_t idle = 0;
  if (!benchmark_cpu_idle_us(0, &idle) || !benchmark_cpu_idle_us(1, &idle)) {
    g_state.store(BENCHMARK_TELEMETRY_UNINITIALIZED);
    return ESP_ERR_INVALID_STATE;
  }
  g_config = *config;
  g_result.application_entry = capture_snapshot(0);
  std::thread(telemetry_thread).detach();
  return ESP_OK;
}

extern "C" esp_err_t benchmark_telemetry_start(void)
{
  uint32_t expected = BENCHMARK_TELEMETRY_READY;
  if (!g_state.compare_exchange_strong(expected, BENCHMARK_TELEMETRY_STARTING)) {
    return ESP_ERR_INVALID_STATE;
  }
  g_start_requested.store(true, std::memory_order_release);
  return ESP_OK;
}

extern "C" esp_err_t benchmark_telemetry_wait_started(uint32_t timeout_ms)
{
  return wait_for_state(timeout_ms, false);
}

extern "C" esp_err_t benchmark_telemetry_wait_finished(uint32_t timeout_ms)
{
  return wait_for_state(timeout_ms, true);
}

extern "C" benchmark_telemetry_state_t benchmark_telemetry_state(void)
{
  return (benchmark_telemetry_state_t)g_state.load(std::memory_order_acquire);
}

extern "C" const benchmark_telemetry_result_t *benchmark_telemetry_result(void)
{
  return benchmark_telemetry_state() == BENCHMARK_TELEMETRY_COMPLETE
             ? &g_result
             : nullptr;
}

extern "C" esp_err_t benchmark_telemetry_emit_records(
    const char *run_token,
    benchmark_telemetry_stream_state_t *stream,
    benchmark_telemetry_record_sink_t sink,
    void *sink_context)
{
  if (!valid_run_token(run_token) || stream == nullptr || sink == nullptr) {
    return ESP_ERR_INVALID_ARG;
  }
  if (benchmark_telemetry_state() != BENCHMARK_TELEMETRY_COMPLETE) {
    return ESP_ERR_INVALID_STATE;
  }

  char buffer[kRecordBufferBytes] = {};
  int length = format_window_snapshot(
      buffer, "BENCH_WINDOW_START", run_token, stream->next_record_seq, 1,
      g_result.marker_start_pre_us, g_result.marker_start_post_us,
      g_result.window_start);
  if (!emit_record(*stream, sink, sink_context, buffer, length)) {
    return ESP_FAIL;
  }

  for (uint32_t i = 0; i < BENCHMARK_TELEMETRY_INTERVAL_COUNT; ++i) {
    length = format_snapshot(buffer, "BENCH_SAMPLE", run_token,
                             stream->next_record_seq, (int32_t)i,
                             g_result.intervals[i]);
    if (!emit_record(*stream, sink, sink_context, buffer, length)) {
      return ESP_FAIL;
    }
  }

  length = format_window_snapshot(
      buffer, "BENCH_WINDOW_END", run_token, stream->next_record_seq, 0,
      g_result.marker_end_pre_us, g_result.marker_end_post_us,
      g_result.window_end);
  if (!emit_record(*stream, sink, sink_context, buffer, length)) {
    return ESP_FAIL;
  }

  for (uint32_t i = 0; i < g_result.task_count; ++i) {
    const benchmark_telemetry_task_record_t &task = g_result.tasks[i];
    length = std::snprintf(
        buffer, kRecordBufferBytes,
        "BENCH_TASK schema=%u run_token=%s record_seq=%" PRIu32
        " index=%" PRIu32 " name=%s task_number=%" PRIu32
        " runtime_us=%" PRIu32 " stack_hwm_bytes=%" PRIu32
        " priority=%" PRIu32 " core_affinity=%" PRId32
        " state=%" PRIu32,
        BENCHMARK_TELEMETRY_SCHEMA_VERSION, run_token, stream->next_record_seq, i,
        task.name, task.task_number, task.runtime_counter_us,
        task.stack_high_watermark_bytes, task.current_priority,
        task.core_affinity, task.state);
    if (!emit_record(*stream, sink, sink_context, buffer, length)) {
      return ESP_FAIL;
    }
  }

  length = std::snprintf(
      buffer, kRecordBufferBytes,
      "BENCH_ALLOC_FAIL schema=%u run_token=%s record_seq=%" PRIu32
      " present=%u count=%" PRIu32 " first_size=%" PRIu32
      " first_caps=0x%08" PRIx32 " first_time_us=%" PRId64,
      BENCHMARK_TELEMETRY_SCHEMA_VERSION, run_token, stream->next_record_seq,
      g_result.first_allocation_failure_present ? 1U : 0U,
      g_result.allocation_failure_count, g_result.first_allocation_failure_size,
      g_result.first_allocation_failure_caps,
      g_result.first_allocation_failure_time_us);
  if (!emit_record(*stream, sink, sink_context, buffer, length)) {
    return ESP_FAIL;
  }

  return ESP_OK;
}
