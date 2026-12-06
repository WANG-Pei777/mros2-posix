/* F2 board evaluation: ROS 2 services against a real ROS 2 peer.
 *
 * Reply conventions are those of interop/mros2_interop.cpp and the f2_interop
 * package (Trigger: "<side> #k"; SetBool: success = data, "on"/"off";
 * AddTwoInts: a + b, with a = i and b = 1000003 i).
 *
 * Console lines, all space-separated key=value after the tag:
 *   F2B  boot / build settings
 *   F2S  server status, every F2_EVAL_REPORT_PERIOD_S
 *   F2R  one line per client call, after the run
 *   F2E  client summary (ends a client run)
 *   F2C  CPU busy (ppm) over the measured window, from the idle counters
 *   F2X  failure
 *
 * platform/templates.hpp is generated from main/*.cpp into a directory shared
 * by every workspace. The next line keeps it a superset of what the String
 * firmwares need, so an incremental rebuild of those after this one still
 * links: create_publisher<std_msgs::msg::String> create_subscription
 */
// generator hint: create_subscription<std_msgs::msg::String>

#include "mros2.h"
#include "rtps/utils/OpProfile.h"
#include "mros2-platform.h"

#include "example_interfaces/srv/add_two_ints.hpp"
#include "std_srvs/srv/set_bool.hpp"
#include "std_srvs/srv/trigger.hpp"

#include "benchmark_control_probe.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

using std_srvs::srv::SetBool;
using std_srvs::srv::Trigger;
using AddTwoInts = example_interfaces::srv::AddTwoInts;
using mros2::CallStatus;

constexpr uint32_t kCalls = F2_EVAL_CALLS;
constexpr uint32_t kPeriodMs = F2_EVAL_PERIOD_MS;
constexpr uint32_t kTimeoutMs = F2_EVAL_TIMEOUT_MS;
constexpr uint32_t kReportPeriodMs = F2_EVAL_REPORT_PERIOD_S * 1000U;
constexpr uint32_t kMatchTimeoutMs = 120000;
constexpr uint32_t kSettleMs = F2_EVAL_SETTLE_MS;
constexpr uint32_t kConfirmMs = F2_EVAL_CONFIRM_MS;
constexpr uint32_t kPollMs = 100;
constexpr uint32_t kDrainExtraMs = 500;
constexpr uint32_t kTaskStack = 8192;
constexpr int64_t kBFactor = 1000003;
constexpr uint8_t kStatusNotSent = 0xff;

void print_heap_fields(const char *tag)
{
  std::printf("%s heap_free=%" PRIu32 " heap_min=%" PRIu32 "\n", tag,
              static_cast<uint32_t>(esp_get_free_heap_size()),
              static_cast<uint32_t>(esp_get_minimum_free_heap_size()));
}

// CPU over one window, from the same idle counters BENCH_SAMPLE uses.
class CpuWindow {
public:
  bool start()
  {
    state_ = {};
    const bool ok = benchmark_control_probe_init(&state_) == ESP_OK &&
                    benchmark_control_probe_start(&state_) == ESP_OK;
#if defined(MROS2_OP_PROFILE) && MROS2_OP_PROFILE
    rtps::prof::windowStart();
#endif
    return ok;
  }
  void finish_and_print(uint32_t index)
  {
    benchmark_control_probe_result_t result = {};
    if (benchmark_control_probe_finish(&state_, &result) != ESP_OK) {
      std::printf("F2X stage=cpu_finish\n");
      return;
    }
    std::printf("F2C window=%" PRIu32 " busy_core0_ppm=%" PRIu32
                " busy_core1_ppm=%" PRIu32 " busy_mean_ppm=%" PRIu32
                " fault=%" PRIu32 "\n",
                index, result.busy_core0_ppm, result.busy_core1_ppm,
                result.busy_mean_ppm, result.fault_flags);
#if defined(MROS2_OP_PROFILE) && MROS2_OP_PROFILE
    char tag[16];
    std::snprintf(tag, sizeof(tag), "f2w%" PRIu32, index);
    rtps::prof::windowDump(tag);
#endif
  }

private:
  benchmark_control_probe_state_t state_ = {};
};

#if F2_EVAL_ROLE == 0

std::atomic<uint32_t> g_served{0};

[[maybe_unused]] void on_trigger(const Trigger::Request *, Trigger::Response *res)
{
  res->success = true;
  res->message = "mros2 #" + std::to_string(++g_served);
}
[[maybe_unused]] void on_set_bool(const SetBool::Request *req, SetBool::Response *res)
{
  ++g_served;
  res->success = req->data;
  res->message = req->data ? "on" : "off";
}
[[maybe_unused]] void on_add(const AddTwoInts::Request *req, AddTwoInts::Response *res)
{
  ++g_served;
  res->sum = req->a + req->b;
}

mros2::Service *g_service = nullptr;

void server_report_task(void *)
{
  CpuWindow cpu;
  bool has_window = cpu.start();
  for (uint32_t index = 0;; ++index) {
    osDelay(kReportPeriodMs);
    if (has_window) {
      cpu.finish_and_print(index);
    }
    std::printf("F2S t_us=%" PRId64 " matched=%d requests=%" PRIu32
                " replies=%" PRIu32 " reply_rejects=%" PRIu32
                " malformed=%" PRIu32 " served=%" PRIu32 "\n",
                esp_timer_get_time(), g_service->matched() ? 1 : 0,
                g_service->request_count(), g_service->reply_count(),
                g_service->reply_reject_count(),
                g_service->malformed_request_count(), g_served.load());
    print_heap_fields("F2S");
    std::fflush(stdout);
    has_window = cpu.start();
  }
}

#else // client

struct Call {
  int64_t send_us;
  int32_t rtt_us;
  int64_t a;
  uint8_t status;
  bool data;
  bool correct;
};

Call g_calls[kCalls + 1];
int32_t g_sorted[kCalls + 1];

int64_t expected_b(int64_t a) { return kBFactor * a; }

[[maybe_unused]] void fill(Trigger::Request &, Call &, uint32_t) {}
[[maybe_unused]] void fill(SetBool::Request &r, Call &c, uint32_t i)
{
  r.data = c.data = (i % 2U) != 0;
}
[[maybe_unused]] void fill(AddTwoInts::Request &r, Call &c, uint32_t i)
{
  c.a = i;
  r.a = c.a;
  r.b = expected_b(c.a);
}

[[maybe_unused]] bool correct_reply(const Call &, const Trigger::Response &r)
{
  return r.success && r.message.rfind("rclcpp #", 0) == 0;
}
[[maybe_unused]] bool correct_reply(const Call &c, const SetBool::Response &r)
{
  return r.success == c.data && r.message == (c.data ? "on" : "off");
}
[[maybe_unused]] bool correct_reply(const Call &c, const AddTwoInts::Response &r)
{
  return r.sum == c.a + expected_b(c.a);
}

// Runs on the receive path (OK, BAD_REPLY) or the sending thread (TIMEOUT).
template <class SrvT>
void on_reply(const typename SrvT::Response *response, CallStatus status,
              void *arg)
{
  Call &call = g_calls[reinterpret_cast<intptr_t>(arg)];
  call.correct = response != nullptr && correct_reply(call, *response);
  call.rtt_us = static_cast<int32_t>(esp_timer_get_time() - call.send_us);
  call.status = static_cast<uint8_t>(status);
}

int32_t percentile_us(uint32_t count, uint32_t percent)
{
  if (count == 0) {
    return -1;
  }
  return g_sorted[(count - 1) * percent / 100U];
}

void print_summary(const mros2::ClientStats *stats, uint32_t sent_calls)
{
  uint32_t ok = 0, wrong = 0, timeouts = 0, bad = 0, rejected = 0, none = 0;
  uint32_t rtt_count = 0;
  for (uint32_t i = 1; i <= sent_calls; ++i) {
    const Call &call = g_calls[i];
    std::printf("F2R call=%" PRIu32 " status=%u correct=%d rtt_us=%" PRId32 "\n",
                i, call.status, call.correct ? 1 : 0, call.rtt_us);
    if (i % 32U == 0) {
      std::fflush(stdout);
      osDelay(20); // keeps the UART FIFO from dropping lines
    }
    switch (static_cast<CallStatus>(call.status)) {
      case CallStatus::OK:
        call.correct ? ++ok : ++wrong;
        if (call.correct) {
          g_sorted[rtt_count++] = call.rtt_us;
        }
        break;
      case CallStatus::TIMEOUT: ++timeouts; break;
      case CallStatus::BAD_REPLY: ++bad; break;
      case CallStatus::REJECTED: ++rejected; break;
      default: ++none; break;
    }
  }
  std::sort(g_sorted, g_sorted + rtt_count);
  std::printf("F2E calls=%" PRIu32 " correct=%" PRIu32 " wrong=%" PRIu32
              " timeouts=%" PRIu32 " bad=%" PRIu32 " rejected=%" PRIu32
              " unfinished=%" PRIu32 " rtt_p50_us=%" PRId32
              " rtt_p95_us=%" PRId32 " rtt_p99_us=%" PRId32
              " rtt_max_us=%" PRId32 " stack_unmatched_replies=%" PRIu32 "\n",
              sent_calls, ok, wrong, timeouts, bad, rejected, none,
              percentile_us(rtt_count, 50), percentile_us(rtt_count, 95),
              percentile_us(rtt_count, 99),
              rtt_count == 0 ? -1 : g_sorted[rtt_count - 1],
              stats != nullptr ? stats->unmatched_replies.load() : 0U);
  print_heap_fields("F2E");
  std::fflush(stdout);
}

template <class SrvT>
void run_calls(mros2::Client<SrvT> &client)
{
  uint32_t waited_ms = 0;
  while (!client.service_is_ready() && waited_ms < kMatchTimeoutMs) {
    osDelay(kPollMs);
    waited_ms += kPollMs;
  }
  if (!client.service_is_ready()) {
    std::printf("F2X stage=no_match waited_ms=%" PRIu32 "\n", waited_ms);
    return;
  }
  const int64_t ready_us = esp_timer_get_time();
  if (kConfirmMs > 0) {
    bool already = client.service_is_confirmed();
    while (!client.service_is_confirmed() &&
           esp_timer_get_time() - ready_us < int64_t{kConfirmMs} * 1000) {
      osDelay(1);
    }
    std::printf("F2Q confirm already=%d ok=%d wait_us=%" PRId64 "\n", already ? 1 : 0,
                client.service_is_confirmed() ? 1 : 0, esp_timer_get_time() - ready_us);
  }
  osDelay(kSettleMs);
  CpuWindow cpu;
  const bool has_window = cpu.start();
  std::printf("F2B stage=calls_start t_us=%" PRId64 "\n", esp_timer_get_time());
  std::fflush(stdout);

  int64_t next_us = esp_timer_get_time();
  for (uint32_t i = 1; i <= kCalls; ++i) {
    while (esp_timer_get_time() < next_us) {
      osDelay(1);
    }
    next_us += int64_t{kPeriodMs} * 1000;
    client.check_timeouts();
    Call &call = g_calls[i];
    call.status = kStatusNotSent;
    typename SrvT::Request request;
    fill(request, call, i);
    call.send_us = esp_timer_get_time();
    if (!client.async_send_request(request, &on_reply<SrvT>,
                                   reinterpret_cast<void *>(intptr_t{i}),
                                   kTimeoutMs)) {
      call.status = static_cast<uint8_t>(CallStatus::REJECTED);
    }
  }
  const int64_t drain_end_us =
      esp_timer_get_time() + int64_t{kTimeoutMs + kDrainExtraMs} * 1000;
  while (esp_timer_get_time() < drain_end_us) {
    client.check_timeouts();
    osDelay(50);
  }
  if (has_window) {
    cpu.finish_and_print(0);
  }
  print_summary(client.stats(), kCalls);
}

template <class SrvT>
void client_task(void *arg)
{
  run_calls(*static_cast<mros2::Client<SrvT> *>(arg));
  osDelay(osWaitForever);
}

#endif // F2_EVAL_ROLE

void start_task(osThreadFunc_t fn, void *arg, const char *name)
{
  osThreadAttr_t attr = {};
  attr.name = name;
  attr.stack_size = kTaskStack;
  attr.priority = static_cast<osPriority_t>(24);
  if (osThreadNew(fn, arg, &attr) == nullptr) {
    std::printf("F2X stage=task_create\n");
  }
}

} // namespace

extern "C" void app_main(void)
{
  std::printf("F2B role=%d srv=%d calls=%" PRIu32 " period_ms=%" PRIu32
              " timeout_ms=%" PRIu32 " max_pending=%d history=%d\n",
              F2_EVAL_ROLE, F2_EVAL_SRV, kCalls, kPeriodMs, kTimeoutMs,
              MROS2_CLIENT_MAX_PENDING, MROS2_RTPS_HISTORY_CAPACITY);
  if (!mros2_platform_network_connect()) {
    std::printf("F2X stage=network\n");
    return;
  }
  mros2::init(0, nullptr);
  mros2::Node node = mros2::Node::create_node("f2_service_eval");
  print_heap_fields("F2B");

#if F2_EVAL_ROLE == 0
#if F2_EVAL_SRV == 0
  static mros2::Service service = node.create_service<std_srvs::srv::Trigger>("mros2_trigger", on_trigger);
#elif F2_EVAL_SRV == 1
  static mros2::Service service = node.create_service<std_srvs::srv::SetBool>("mros2_setbool", on_set_bool);
#else
  static mros2::Service service = node.create_service<example_interfaces::srv::AddTwoInts>("mros2_addtwoints", on_add);
#endif
  g_service = &service;
  std::printf("F2B stage=server_ready name=%s\n", service.service_name.c_str());
  start_task(server_report_task, nullptr, "F2Report");
#else
#if F2_EVAL_SRV == 0
  static auto client = node.create_client<std_srvs::srv::Trigger>("ros2_trigger");
  start_task(client_task<Trigger>, &client, "F2Client");
#elif F2_EVAL_SRV == 1
  static auto client = node.create_client<std_srvs::srv::SetBool>("ros2_setbool");
  start_task(client_task<SetBool>, &client, "F2Client");
#else
  static auto client = node.create_client<example_interfaces::srv::AddTwoInts>("ros2_addtwoints");
  start_task(client_task<AddTwoInts>, &client, "F2Client");
#endif
#endif
  std::fflush(stdout);
  for (;;) {
    mros2::spin();
  }
}
