/* C3 G1a: does a bulk Reliable topic hurt a small critical topic on the same board?
 *
 *   c3_ctrl  C3_CTRL_HZ Hz, C3_CTRL_BYTES B, Reliable KEEP_LAST 40   (critical, D = 50 ms)
 *   c3_bulk  C3_BULK_BURST x C3_BULK_BYTES B every C3_BULK_PERIOD_MS (image-like)
 *            C3_BULK=0 off | C3_BULK_BE=1 Best Effort | C3_BULK_LIFESPAN_MS>0 Lifespan (give-up)
 * Payload "<C|B>:<seq>:<wall_us>:" padded with 'x'. wall_us = CLOCK_REALTIME, so the host
 * computes one-way delay with the Pi-Jetson clock offset (clock_offset.py).
 *
 * Console: C3B boot/stage, C3S status every 5 s, C3E summary.
 * generator hint: create_publisher<std_msgs::msg::String>
 */
#include "mros2.h"
#include "mros2-platform.h"
#include "std_msgs/msg/string.hpp"

#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <thread>

#ifndef C3_CTRL_HZ
#define C3_CTRL_HZ 100
#endif
#ifndef C3_CTRL_BYTES
#define C3_CTRL_BYTES 64
#endif
#ifndef C3_BULK
#define C3_BULK 1
#endif
#ifndef C3_BULK_BYTES
#define C3_BULK_BYTES 4000
#endif
#ifndef C3_BULK_BURST
#define C3_BULK_BURST 5
#endif
#ifndef C3_BULK_PERIOD_MS
#define C3_BULK_PERIOD_MS 100
#endif
#ifndef C3_BULK_BE
#define C3_BULK_BE 0
#endif
#ifndef C3_BULK_LIFESPAN_MS
#define C3_BULK_LIFESPAN_MS 0
#endif
// Bulk admission at the board (the bottleneck queue is not ours to reorder):
//   0 = none (publish every sample)
//   1 = ACK-clocked per sample: a sample is published only if every earlier
//       bulk sample is acknowledged (in flight <= 1 sample), else skipped
//   2 = ACK-clocked per burst: a burst is published only if all is acknowledged
//   3 = deadline window: bulk bytes in flight <= C_hat * (D_ctrl - margin),
//       C_hat = delivery rate measured from the RTPS acknowledgements
//       (bytes acknowledged / time from first unacknowledged send to full
//       acknowledgement). A sample waits for the window until its own
//       deadline would be missed, then is skipped (fresher data follows).
#ifndef C3_BULK_GATE
#define C3_BULK_GATE 0
#endif
#ifndef C3_GATE_BUDGET_MS
#define C3_GATE_BUDGET_MS 35
#endif
#ifndef C3_DURATION_S
#define C3_DURATION_S 60
#endif

namespace {

static_assert(C3_BULK_BYTES <= 4000, "MAX_FRAGMENTED_SAMPLE_SIZE is 4096 incl. CDR header");
static_assert(1000 % C3_CTRL_HZ == 0, "control period must be whole ms");

mros2::Publisher g_ctrl;
mros2::Publisher g_bulk;
std::atomic<bool> g_go{false};
std::atomic<uint32_t> g_ctrl_pub{0}, g_ctrl_fail{0}, g_bulk_pub{0}, g_bulk_fail{0}, g_bulk_skip{0};

// Deadline-window state (gate 3), bulk thread only.
struct Window {
  uint32_t inflight = 0;      // bytes published since the last full acknowledgement
  int64_t first_us = 0;       // time of the first of those
  double rate = 0;            // C_hat, bytes per microsecond (0 = unknown)
  uint32_t samples = 0;
  void poll(int64_t now) {
    if (inflight == 0 || !g_bulk.all_acknowledged()) return;
    const double r = double(inflight) / double(now - first_us > 500 ? now - first_us : 500);
    rate = samples == 0 ? r : 0.5 * rate + 0.5 * r;
    ++samples;
    inflight = 0;
  }
  bool admits(uint32_t bytes) const {
    if (inflight == 0) return true;  // always one sample in flight
    if (rate <= 0) return false;
    return inflight + bytes <= rate * C3_GATE_BUDGET_MS * 1000.0;
  }
  void sent(uint32_t bytes, int64_t now) {
    if (inflight == 0) first_us = now;
    inflight += bytes;
  }
} g_win;

int64_t mono_us()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return int64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
}

int64_t wall_us()
{
  timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return int64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
}

void sleep_until(timespec &t, uint32_t add_ms)
{
  t.tv_nsec += long(add_ms) * 1000000L;
  while (t.tv_nsec >= 1000000000L) {
    t.tv_nsec -= 1000000000L;
    ++t.tv_sec;
  }
  clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr);
}

std::string payload(char tag, uint32_t seq, uint32_t size)
{
  char head[48];
  const int n = std::snprintf(head, sizeof(head), "%c:%" PRIu32 ":%" PRId64 ":", tag, seq, wall_us());
  std::string s(head, size_t(n));
  if (s.size() < size) s.append(size - s.size(), 'x');
  return s;
}

void run_topic(mros2::Publisher *pub, char tag, uint32_t period_ms, uint32_t burst, uint32_t bytes,
               std::atomic<uint32_t> *ok, std::atomic<uint32_t> *fail)
{
  while (!g_go.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  uint32_t seq = 0;
  const uint32_t periods = C3_DURATION_S * 1000U / period_ms;
  const bool gated = tag == 'B' && C3_BULK_GATE != 0;
  for (uint32_t p = 0; p < periods; ++p) {
    const bool burstOk = !(gated && C3_BULK_GATE == 2) || pub->all_acknowledged();
    const int64_t created = mono_us();
    for (uint32_t k = 0; k < burst; ++k) {
      bool go = !gated;
      if (gated && C3_BULK_GATE == 1) go = pub->all_acknowledged();
      if (gated && C3_BULK_GATE == 2) go = burstOk;
      if (gated && C3_BULK_GATE == 3) {
        // wait for the window, but not past the point where this sample
        // could no longer make its own deadline (period length, 100 ms)
        while (true) {
          const int64_t now = mono_us();
          g_win.poll(now);
          if (g_win.admits(bytes)) { go = true; break; }
          if (now - created > int64_t(period_ms) * 1000 - 5000) break;
          std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
      }
      if (!go) { ++seq; g_bulk_skip.fetch_add(1); continue; }
      std_msgs::msg::String m;
      m.data = payload(tag, seq++, bytes);
      const bool okp = pub->publish(m);
      (okp ? ok : fail)->fetch_add(1);
      if (okp && gated && C3_BULK_GATE == 3) g_win.sent(bytes + 60, mono_us());
    }
    sleep_until(t, period_ms);
  }
}

}  // namespace

int main(int, char **)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (!mros2_platform_network_connect()) {
    std::printf("C3X stage=network\n");
    return 1;
  }
  std::printf("C3B gate=%d budget_ms=%d\n", C3_BULK_GATE, C3_GATE_BUDGET_MS);
  std::printf("C3B ctrl_hz=%d ctrl_bytes=%d bulk=%d bulk_bytes=%d burst=%d bulk_period_ms=%d bulk_be=%d "
              "bulk_lifespan_ms=%d duration_s=%d\n", C3_CTRL_HZ, C3_CTRL_BYTES, C3_BULK, C3_BULK_BYTES,
              C3_BULK_BURST, C3_BULK_PERIOD_MS, C3_BULK_BE, C3_BULK_LIFESPAN_MS, C3_DURATION_S);
  mros2::init(0, nullptr);
  mros2::Node node = mros2::Node::create_node("c3_board");
  mros2::QoSProfile cq = mros2::QoSProfile::reliable();
  cq.depth = 40;
  g_ctrl = node.create_publisher<std_msgs::msg::String>("c3_ctrl", cq);
#if C3_BULK
  mros2::QoSProfile bq = C3_BULK_BE ? mros2::QoSProfile::best_effort() : mros2::QoSProfile::reliable();
  bq.depth = 10;
  if (C3_BULK_LIFESPAN_MS > 0) bq.lifespan = mros2::Duration::from_ms(C3_BULK_LIFESPAN_MS);
  g_bulk = node.create_publisher<std_msgs::msg::String>("c3_bulk", bq);
#endif
  const auto t0 = std::chrono::steady_clock::now();
  while (!(g_ctrl.matched() && (!C3_BULK || g_bulk.matched()))) {
    if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(60)) {
      std::printf("C3X stage=match_timeout ctrl=%d bulk=%d\n", g_ctrl.matched(), C3_BULK ? g_bulk.matched() : -1);
      return 1;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  std::printf("C3B stage=matched\n");
  std::this_thread::sleep_for(std::chrono::seconds(3));
  std::thread tc(run_topic, &g_ctrl, 'C', 1000U / C3_CTRL_HZ, 1U, uint32_t(C3_CTRL_BYTES), &g_ctrl_pub, &g_ctrl_fail);
#if C3_BULK
  std::thread tb(run_topic, &g_bulk, 'B', uint32_t(C3_BULK_PERIOD_MS), uint32_t(C3_BULK_BURST),
                 uint32_t(C3_BULK_BYTES), &g_bulk_pub, &g_bulk_fail);
#endif
  std::printf("C3B stage=publishing t0_wall_us=%" PRId64 "\n", wall_us());
  g_go = true;
  for (int s = 5; s <= C3_DURATION_S; s += 5) {
    std::this_thread::sleep_for(std::chrono::seconds(5));
    std::printf("C3S t_s=%d ctrl=%" PRIu32 "/%" PRIu32 " bulk=%" PRIu32 "/%" PRIu32 "\n", s, g_ctrl_pub.load(),
                g_ctrl_fail.load(), g_bulk_pub.load(), g_bulk_fail.load());
  }
  tc.join();
#if C3_BULK
  tb.join();
#endif
  std::this_thread::sleep_for(std::chrono::seconds(3));
  std::printf("C3E ctrl_pub=%" PRIu32 " ctrl_fail=%" PRIu32 " bulk_pub=%" PRIu32 " bulk_fail=%" PRIu32
              " bulk_skip=%" PRIu32 " gate=%d rate_samples=%" PRIu32 " rate_kbps=%.0f\n",
              g_ctrl_pub.load(), g_ctrl_fail.load(), g_bulk_pub.load(), g_bulk_fail.load(),
              g_bulk_skip.load(), C3_BULK_GATE, g_win.samples, g_win.rate * 8000.0);
  std::printf("C3B stage=done\n");
  std::fflush(stdout);
  std::_Exit(0);
}
