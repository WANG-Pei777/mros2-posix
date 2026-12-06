/* F3-c board evaluation: writer-side send priority on three Best Effort topics.
 *
 * Workload (sim/dynqos_multitopic, bulk split into 5 x 1200 B to avoid
 * fragmentation):
 *   f3_control  50 Hz   120 B  deadline  50 ms  transport_priority 3
 *   f3_state    20 Hz   230 B  deadline 100 ms  transport_priority 2
 *   f3_bulk     10 Hz 5x1200 B deadline 200 ms  transport_priority 1
 * The PC echoes every control message on f3_control_reply; the board
 * measures that round trip. The PC also timestamps every arrival, which gives
 * the one-way on-time rates (f3_host.py / f3_analyze.py).
 *
 * Payload: "<C|S|B>:<seq>:<board_us>:" padded with 'x' to the topic size.
 *
 * Console lines (key=value after the tag):
 *   F3B  boot / build settings, stage changes
 *   F3S  status every F3P_REPORT_PERIOD_S
 *   F3E  final summary (published, publish failures, control RTT, queue stats)
 *   F3X  failure
 *
 * generator hint: create_publisher<std_msgs::msg::String> create_subscription
 */
// generator hint: create_subscription<std_msgs::msg::String>

#include "mros2.h"
#include "mros2-platform.h"
#include "std_msgs/msg/string.hpp"

#if MROS2_PRIORITY_SEND
#include "rtps/communication/PrioritySender.h"
#endif

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

struct TopicSpec {
  const char *name;
  char tag;
  uint32_t period_ms;
  uint32_t burst;       // messages per period
  uint32_t size_bytes;  // string length per message
  int32_t priority;
};

constexpr TopicSpec kControl{"f3_control", 'C', 20, 1, 120, 3};
constexpr TopicSpec kState{"f3_state", 'S', 50, 1, 230, 2};
constexpr TopicSpec kBulk{"f3_bulk", 'B', 100, 5, 1200, 1};

constexpr uint32_t kDurationMs = F3P_DURATION_S * 1000U;
constexpr uint32_t kReportPeriodMs = F3P_REPORT_PERIOD_S * 1000U;
constexpr uint32_t kMatchTimeoutMs = 120000;
constexpr uint32_t kSettleMs = 3000;
constexpr uint32_t kGraceMs = 3000;
constexpr uint32_t kTaskStack = 6144;
constexpr uint32_t kMaxControl = kDurationMs / kControl.period_ms + 16;
constexpr uint16_t kRttNone = 0xffff;

struct TopicRun {
  const TopicSpec *spec;
  mros2::Publisher *pub;
  std::atomic<uint32_t> published{0};
  std::atomic<uint32_t> failed{0};
};

mros2::Publisher g_control_pub;
mros2::Publisher g_state_pub;
mros2::Publisher g_bulk_pub;
TopicRun g_runs[3] = {{&kControl, &g_control_pub}, {&kState, &g_state_pub}, {&kBulk, &g_bulk_pub}};

std::array<uint16_t, kMaxControl> g_rtt_ms;  // per control seq, kRttNone if no echo
std::atomic<uint32_t> g_replies{0};
std::atomic<uint32_t> g_bad_replies{0};
std::atomic<int64_t> g_start_us{0};
std::atomic<bool> g_publishing{false};

int64_t now_us() { return esp_timer_get_time(); }

void print_heap(const char *tag)
{
  std::printf("%s heap_free=%" PRIu32 " heap_min=%" PRIu32 "\n", tag,
              static_cast<uint32_t>(esp_get_free_heap_size()),
              static_cast<uint32_t>(esp_get_minimum_free_heap_size()));
}

std::string make_payload(char tag, uint32_t seq, uint32_t size)
{
  char head[48];
  const int n = std::snprintf(head, sizeof(head), "%c:%" PRIu32 ":%" PRId64 ":",
                              tag, seq, now_us());
  std::string data(head, static_cast<size_t>(n));
  if (data.size() < size) {
    data.append(size - data.size(), 'x');
  }
  return data;
}

void on_control_reply(std_msgs::msg::String *msg)
{
  const char *p = msg->data.c_str();
  if (p[0] != 'C' || p[1] != ':') {
    ++g_bad_replies;
    return;
  }
  char *end = nullptr;
  const unsigned long seq = std::strtoul(p + 2, &end, 10);
  if (end == nullptr || *end != ':' || seq >= kMaxControl) {
    ++g_bad_replies;
    return;
  }
  const long long sent_us = std::strtoll(end + 1, nullptr, 10);
  const int64_t rtt_ms = (now_us() - sent_us) / 1000;
  if (g_rtt_ms[seq] == kRttNone) {
    g_rtt_ms[seq] = static_cast<uint16_t>(std::min<int64_t>(rtt_ms, kRttNone - 1));
    ++g_replies;
  }
}

void publisher_task(void *arg)
{
  TopicRun &run = *static_cast<TopicRun *>(arg);
  const TopicSpec &spec = *run.spec;
  while (!g_publishing.load()) {
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  TickType_t wake = xTaskGetTickCount();
  uint32_t seq = 0;
  const uint32_t periods = kDurationMs / spec.period_ms;
  for (uint32_t period = 0; period < periods; ++period) {
    for (uint32_t k = 0; k < spec.burst; ++k) {
      std_msgs::msg::String msg;
      msg.data = make_payload(spec.tag, seq++, spec.size_bytes);
      if (run.pub->publish(msg)) {
        ++run.published;
      } else {
        ++run.failed;
      }
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(spec.period_ms));
  }
  vTaskDelete(nullptr);
}

void print_status(uint32_t elapsed_ms)
{
  std::printf("F3S t_ms=%" PRIu32 " control=%" PRIu32 "/%" PRIu32
              " state=%" PRIu32 "/%" PRIu32 " bulk=%" PRIu32 "/%" PRIu32
              " replies=%" PRIu32,
              elapsed_ms, g_runs[0].published.load(), g_runs[0].failed.load(),
              g_runs[1].published.load(), g_runs[1].failed.load(),
              g_runs[2].published.load(), g_runs[2].failed.load(), g_replies.load());
#if MROS2_PRIORITY_SEND
  const auto q = rtps::prioritysend::stats();
  std::printf(" q_accepted=%" PRIu32 " q_full=%" PRIu32 " q_sent=%" PRIu32
              " q_failed=%" PRIu32 " q_busy_retries=%" PRIu32,
              q.accepted, q.queueFull, q.sent, q.failed, q.busyRetries);
#endif
  std::printf("\n");
}

void print_summary()
{
  const uint32_t sent = g_runs[0].published.load();
  uint32_t n = 0;
  static std::array<uint16_t, kMaxControl> sorted;
  for (uint32_t i = 0; i < std::min(sent, kMaxControl); ++i) {
    if (g_rtt_ms[i] != kRttNone) {
      sorted[n++] = g_rtt_ms[i];
    }
  }
  std::sort(sorted.begin(), sorted.begin() + n);
  auto pick = [&](double q) -> uint32_t {
    return n == 0 ? 0 : sorted[static_cast<uint32_t>(q * (n - 1))];
  };
  uint32_t within_100 = 0;
  for (uint32_t i = 0; i < n; ++i) {
    within_100 += sorted[i] <= 100 ? 1 : 0;
  }
  std::printf("F3E priority_send=%d tx_rate=%d duration_s=%d"
              " control_pub=%" PRIu32 " control_fail=%" PRIu32
              " state_pub=%" PRIu32 " state_fail=%" PRIu32
              " bulk_pub=%" PRIu32 " bulk_fail=%" PRIu32
              " control_replies=%" PRIu32 " bad_replies=%" PRIu32
              " rtt_p50_ms=%" PRIu32 " rtt_p95_ms=%" PRIu32 " rtt_p99_ms=%" PRIu32
              " rtt_min_ms=%" PRIu32 " rtt_max_ms=%" PRIu32
              " rtt_le100_of_sent_ppm=%" PRIu32 "\n",
              MROS2_PRIORITY_SEND, F3P_TX_RATE_CODE, F3P_DURATION_S,
              sent, g_runs[0].failed.load(), g_runs[1].published.load(),
              g_runs[1].failed.load(), g_runs[2].published.load(),
              g_runs[2].failed.load(), n, g_bad_replies.load(), pick(0.5),
              pick(0.95), pick(0.99), n ? sorted[0] : 0, n ? sorted[n - 1] : 0,
              sent ? static_cast<uint32_t>(1000000ULL * within_100 / sent) : 0);
  print_status(kDurationMs);
  print_heap("F3E");
}

void control_task(void *)
{
  const int64_t match_start = now_us();
  while (!(g_control_pub.matched() && g_state_pub.matched() && g_bulk_pub.matched())) {
    if ((now_us() - match_start) / 1000 > kMatchTimeoutMs) {
      std::printf("F3X stage=match_timeout control=%d state=%d bulk=%d\n",
                  g_control_pub.matched(), g_state_pub.matched(), g_bulk_pub.matched());
      vTaskDelete(nullptr);
      return;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  std::printf("F3B stage=matched t_ms=%" PRId64 "\n", (now_us() - match_start) / 1000);
  vTaskDelay(pdMS_TO_TICKS(kSettleMs));
  g_start_us = now_us();
  g_publishing = true;
  std::printf("F3B stage=publishing duration_s=%d\n", F3P_DURATION_S);
  for (uint32_t t = kReportPeriodMs; t < kDurationMs; t += kReportPeriodMs) {
    vTaskDelay(pdMS_TO_TICKS(kReportPeriodMs));
    print_status(t);
  }
  vTaskDelay(pdMS_TO_TICKS(kDurationMs % kReportPeriodMs + kGraceMs));
  print_summary();
  std::printf("F3B stage=done\n");
  std::fflush(stdout);
  vTaskDelete(nullptr);
}

mros2::QoSProfile best_effort_with_priority(int32_t priority)
{
  mros2::QoSProfile qos = mros2::QoSProfile::best_effort();
  qos.transport_priority = priority;
  return qos;
}

void start_task(TaskFunction_t fn, void *arg, const char *name, UBaseType_t prio)
{
  if (xTaskCreate(fn, name, kTaskStack, arg, prio, nullptr) != pdPASS) {
    std::printf("F3X stage=task_create name=%s\n", name);
  }
}

}  // namespace

extern "C" void app_main(void)
{
  g_rtt_ms.fill(kRttNone);
  std::printf("F3B priority_send=%d tx_rate=%d duration_s=%d\n", MROS2_PRIORITY_SEND,
              F3P_TX_RATE_CODE, F3P_DURATION_S);
  if (!mros2_platform_network_connect()) {
    std::printf("F3X stage=network\n");
    return;
  }
  mros2::init(0, nullptr);
  mros2::Node node = mros2::Node::create_node("f3_priority");
  g_control_pub = node.create_publisher<std_msgs::msg::String>(
      kControl.name, best_effort_with_priority(kControl.priority));
  g_state_pub = node.create_publisher<std_msgs::msg::String>(
      kState.name, best_effort_with_priority(kState.priority));
  g_bulk_pub = node.create_publisher<std_msgs::msg::String>(
      kBulk.name, best_effort_with_priority(kBulk.priority));
  static mros2::Subscriber reply_sub = node.create_subscription<std_msgs::msg::String>(
      "f3_control_reply", mros2::QoSProfile::best_effort(), on_control_reply);
  print_heap("F3B");
  std::printf("F3B stage=endpoints_ready\n");

  // Same task priority for the three publishers: the order on the wire comes
  // from the send queue, not from which task runs first.
  for (auto &run : g_runs) {
    start_task(publisher_task, &run, run.spec->name, 20);
  }
  start_task(control_task, nullptr, "F3Control", 19);
  for (;;) {
    mros2::spin();
  }
}
