/* F3-b board evaluation: role switching on the ESP32-S3.
 *
 * Port of seamless/mros2_role_writer.cpp (the Linux run in
 * MROS2_ROLE_RESULTS.md). One node, F3B_ROLES roles, one topic per role
 * ("role_r<k>"); even roles Reliable, odd roles Best Effort. The active role
 * cycles 0, 1, ..., N-1, switching every F3B_SWITCH_MS. The PC runs the
 * unmodified ros2/seamless_qos role_reader, subscribed to every role topic.
 *   F3B_MODE 0  prematched: all N publishers created and matched at start
 *   F3B_MODE 1  lazy_keep:  a role's publisher is created at the first
 *               switch to it and kept (mROS 2 cannot delete an endpoint)
 *   F3B_MODE 2  prefetch:   like lazy_keep, but the next role's publisher is
 *               created F3B_PREFETCH_MS before the switch (predicted next
 *               role: the cycle order), so it is usually matched in time
 *
 * Role sequence (F3B_SEQ):
 *   0  cycle 0, 1, ..., N-1 (default)
 *   1  Markov: from role r the next is succ(r) with F3B_SEQ_P %, otherwise
 *      one of the other roles uniformly; succ() is a fixed random permutation.
 *      Deterministic for a given F3B_SEED, so every mode sees the same sequence.
 * Prefetch predictor (F3B_PREDICT), used by mode 2:
 *   0  cycle order (role + 1)
 *   1  online Markov table: counts[from][to] (N*N bytes); predict the most
 *      frequent successor, no prefetch until the role has a history
 *   2  oracle: the true next role (upper bound)
 * Extra console lines: F3R predict seq= from=r to=r conf=%   and
 *   predicted=0|1|-1 on the switch line (-1: no prediction was made).
 *
 * Payload "<seq> <board_ns> <role>" as role_reader parses it.
 * Console lines:
 *   F3R stage=start|ready|done ...
 *   F3R switch idx= first_seq= from= to= created= first_visit= op_us=
 *   F3R match idx= created= match_ms=      (empty match_ms: never matched)
 *
 * generator hint: create_publisher<std_msgs::msg::String> create_subscription
 */
// generator hint: create_subscription<std_msgs::msg::String>

#include "mros2.h"
#include "rtps/utils/OpProfile.h"
#include "mros2-platform.h"
#include "std_msgs/msg/string.hpp"

#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "posix_mem.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr int kRoles = F3B_ROLES;
constexpr uint32_t kPeriodMs = F3B_PERIOD_MS;
constexpr uint32_t kSwitchMs = F3B_SWITCH_MS;
constexpr int kSwitches = F3B_SWITCHES;
constexpr bool kPrematched = F3B_MODE == 0;
// Mode 3 = prefetch with at most F3B_SLOTS live publishers: before creating
// one more, the least recently used publisher (not the active role) is deleted.
constexpr bool kPrefetch = F3B_MODE == 2 || F3B_MODE == 3;
// Mode 4 = LAPEP (loss-aware predictive endpoint provisioning), see below.
constexpr bool kLapep = F3B_MODE == 4;
#ifndef F3B_SLOTS
#define F3B_SLOTS 2
#endif
constexpr int kSlots = (F3B_MODE == 3 || F3B_MODE == 4) ? F3B_SLOTS : kRoles;
static_assert(kSlots >= 2, "need the active role plus one warm slot");
#ifndef F3B_PREFETCH_MS
#define F3B_PREFETCH_MS 1000
#endif
constexpr uint32_t kPrefetchMs = F3B_PREFETCH_MS;
#ifndef F3B_CONFIRM_MS
#define F3B_CONFIRM_MS 0
#endif
constexpr uint32_t kConfirmMs = F3B_CONFIRM_MS;  // 0: publish at once (old behaviour)
#ifndef F3B_SEQ
#define F3B_SEQ 0
#endif
#ifndef F3B_SEQ_P
#define F3B_SEQ_P 80
#endif
#ifndef F3B_SEED
#define F3B_SEED 1
#endif
#ifndef F3B_PREDICT
#define F3B_PREDICT 0
#endif
#ifndef F3B_LAPEP_V
#define F3B_LAPEP_V 1
#endif
static_assert(F3B_SEQ_P <= 100, "F3B_SEQ_P is a percentage");

// Deterministic role sequence (independent of timing and mode).
class RoleSequence {
public:
  RoleSequence() : state_(F3B_SEED * 2654435761u + 1u)
  {
    for (int r = 0; r < kRoles; ++r) succ_[r] = r;
    // Fisher-Yates until succ has no fixed point (nobody follows itself).
    do {
      for (int i = kRoles - 1; i > 0; --i) {
        const int j = static_cast<int>(rnd() % (i + 1));
        const uint8_t t = succ_[i]; succ_[i] = succ_[j]; succ_[j] = t;
      }
    } while (hasFixedPoint());
  }
  int next(int from)
  {
    if (F3B_SEQ == 0) return (from + 1) % kRoles;
    if (kRoles <= 2 || rnd() % 100 < F3B_SEQ_P) return succ_[from];
    int other = static_cast<int>(rnd() % (kRoles - 2));  // skip from and succ
    for (int r = 0; r < kRoles; ++r) {
      if (r == from || r == succ_[from]) continue;
      if (other-- == 0) return r;
    }
    return succ_[from];
  }
private:
  uint32_t rnd() { state_ = state_ * 1664525u + 1013904223u; return state_ >> 8; }
  bool hasFixedPoint() const
  {
    for (int r = 0; r < kRoles; ++r) if (succ_[r] == r) return true;
    return false;
  }
  uint32_t state_;
  uint8_t succ_[kRoles];
};

// Online next-role predictor: N*N saturating counters.
class MarkovPredictor {
public:
  void observe(int from, int to)
  {
    if (counts_[from][to] == 255) {
      for (auto &c : counts_[from]) c >>= 1;  // keep it adaptive
    }
    ++counts_[from][to];
  }
  // Returns -1 if role `from` has no history; conf = share of the best (%).
  int predict(int from, int *conf) const
  {
    int best = -1, total = 0;
    for (int r = 0; r < kRoles; ++r) {
      total += counts_[from][r];
      if (counts_[from][r] > 0 && (best < 0 || counts_[from][r] > counts_[from][best])) best = r;
    }
    *conf = best < 0 ? 0 : 100 * counts_[from][best] / total;
    return best;
  }
  // Smoothed P(next = to | from), additive prior alpha = 0.5.
  float prob(int from, int to) const
  {
    if (to == from) return 0.0f;
    int total = 0;
    for (int r = 0; r < kRoles; ++r) total += counts_[from][r];
    return (counts_[from][to] + 0.5f) / (total + 0.5f * (kRoles - 1));
  }
private:
  uint8_t counts_[kRoles][kRoles] = {};
};

// Online match-latency estimate per QoS kind (0 Reliable, 1 Best Effort):
// the time from publisher creation to the first matched remote reader, as the
// board itself observes it. Grows with link loss (SEDP repair), so it is the
// loss signal of LAPEP without any extra traffic. Estimate = p90 of the last
// 16 samples; prior until the first sample.
class MatchLatency {
public:
  void add(int kind, uint32_t ms)
  {
    ring_[kind][pos_[kind]] = ms > 65535 ? 65535 : static_cast<uint16_t>(ms);
    pos_[kind] = (pos_[kind] + 1) % kN;
    if (n_[kind] < kN) ++n_[kind];
  }
  uint32_t p90(int kind) const
  {
    if (n_[kind] == 0) return kPrior;
    uint16_t s[kN];
    for (int i = 0; i < n_[kind]; ++i) s[i] = ring_[kind][i];
    for (int i = 1; i < n_[kind]; ++i)  // insertion sort, n <= 16
      for (int j = i; j > 0 && s[j - 1] > s[j]; --j) { const uint16_t t = s[j]; s[j] = s[j - 1]; s[j - 1] = t; }
    return s[(n_[kind] * 9) / 10 < n_[kind] ? (n_[kind] * 9) / 10 : n_[kind] - 1];
  }
  int samples(int kind) const { return n_[kind]; }
private:
  static constexpr int kN = 16;
  static constexpr uint32_t kPrior = 3 * F3B_PERIOD_MS;
  uint16_t ring_[2][kN] = {};
  int pos_[2] = {}, n_[2] = {};
};
constexpr uint32_t kMatchTimeoutMs = 60000;
constexpr uint32_t kSettleMs = 1000;
constexpr uint32_t kDrainMs = 2000;
static_assert(kSwitchMs % kPeriodMs == 0, "switch interval must be whole periods");
static_assert(!kPrefetch || (kPrefetchMs % kPeriodMs == 0 && kPrefetchMs < kSwitchMs),
              "prefetch lead must be whole periods and shorter than a switch interval");

mros2::Node *g_node = nullptr;
mros2::Publisher g_pubs[kRoles];
bool g_created[kRoles] = {};
MarkovPredictor g_predictor;
MatchLatency g_matchLat;
int64_t g_createdUs[kRoles] = {};
bool g_matchPending[kRoles] = {};

int64_t now_us() { return esp_timer_get_time(); }

void make_publisher(int role)
{
  const mros2::QoSProfile qos =
      role % 2 ? mros2::QoSProfile::best_effort() : mros2::QoSProfile::reliable();
  // Keep the arrow operator off the next line: the header generator takes the
  // text between the first angle brackets on it as the message type.
  mros2::Node &node = *g_node;
  g_pubs[role] = node.create_publisher<std_msgs::msg::String>(
      "role_r" + std::to_string(role), qos);
  g_created[role] = true;
  g_createdUs[role] = now_us();
  g_matchPending[role] = true;
}

int g_evictions = 0;

// ---- LAPEP: loss-aware predictive endpoint provisioning (F3B_MODE 4) ----
// Keep warm the K-1 roles with the highest expected saving
//   score(r | base) = P(next = r | base) * d(kind(r))
// where d = measured match latency (p90) of that QoS kind: a role that is not
// warm costs its match latency at the switch, so this is the expected gap
// avoided. A warm publisher is replaced only by a candidate with a higher
// score (otherwise: lazy fallback). Provisioning starts lead = max d + one
// period before the switch, so the lead follows the link loss.
int qos_kind(int role) { return role % 2; }  // even Reliable, odd Best Effort

// v2 (F3B_LAPEP_V 2): two-step horizon P1 + 0.5 * P2, with
//   P2(r | base) = sum_m P(m | base) * P(r | m)
// so a role the walk soon returns to (short cycles) is not evicted, and a
// recency tie-break so that, before the table has data, LAPEP acts like LRU.
int g_lastUse[kRoles] = {};  // seq of the last publish / creation
int g_seqNow = 1;
float lapep_score(int base, int r)
{
  float p = g_predictor.prob(base, r);
  if (F3B_LAPEP_V >= 2) {
    float p2 = 0.0f;
    for (int m = 0; m < kRoles; ++m) {
      if (m != base) p2 += g_predictor.prob(base, m) * g_predictor.prob(m, r);
    }
    p += 0.5f * p2 + 1e-3f * static_cast<float>(g_lastUse[r]) / static_cast<float>(g_seqNow + 1);
  }
  return p * static_cast<float>(g_matchLat.p90(qos_kind(r)));
}
// A planned (non-forced) replacement needs this much more score (v2).
constexpr float kLapepMargin = F3B_LAPEP_V >= 2 ? 1.2f : 1.0f;

// Called every tick: record match latency samples of newly created publishers.
void observe_matches(int seq)
{
  for (int r = 0; r < kRoles; ++r) {
    if (g_created[r] && g_matchPending[r] && g_pubs[r].matched_reader_count() > 0) {
      const uint32_t ms = static_cast<uint32_t>((now_us() - g_createdUs[r]) / 1000);
      g_matchLat.add(qos_kind(r), ms);
      g_matchPending[r] = false;
      std::printf("F3R matchlat seq=%d role=r%d kind=%d ms=%" PRIu32 "\n", seq, r, qos_kind(r), ms);
    }
  }
}

int live_publishers()
{
  int live = 0;
  for (bool c : g_created) live += c ? 1 : 0;
  return live;
}

// Create `role` if needed. When all kSlots are taken, delete a victim (never
// `active` or `role`): LRU, or for LAPEP the lowest score seen from `base`.
// LAPEP without `force` keeps the slot if the victim scores at least as high
// as `role` (lazy fallback). Returns true if a publisher was created.
bool ensure_publisher(int role, int active, int seq, int base = -1, bool force = true)
{
  if (g_created[role]) {
    return false;
  }
  if (live_publishers() >= kSlots) {
    int victim = -1;
    for (int r = 0; r < kRoles; ++r) {
      if (!g_created[r] || r == active || r == role) continue;
      if (victim < 0) { victim = r; continue; }
      if (kLapep ? lapep_score(base, r) < lapep_score(base, victim)
                 : g_lastUse[r] < g_lastUse[victim]) {
        victim = r;
      }
    }
    if (kLapep && !force && victim >= 0 && kLapepMargin * lapep_score(base, victim) >= lapep_score(base, role)) {
      return false;
    }
    if (victim >= 0) {
      const int64_t t0 = now_us();
      const bool ok = g_node->destroy_publisher(g_pubs[victim]);
      g_created[victim] = false;
      ++g_evictions;
      std::printf("F3R evict seq=%d role=r%d ok=%d op_us=%" PRId64 "\n", seq, victim, ok ? 1 : 0,
                  now_us() - t0);
    }
  }
  make_publisher(role);
  g_lastUse[role] = seq;
  return true;
}

bool all_created_matched()
{
  for (int r = 0; r < kRoles; ++r) {
    if (g_created[r] && !g_pubs[r].matched()) {
      return false;
    }
  }
  return true;
}

void role_task(void *)
{
  const int64_t started = now_us();
  const int at_start = kPrematched ? kRoles : 1;
  for (int r = 0; r < at_start; ++r) {
    make_publisher(r);
  }
  bool visited[kRoles] = {};
  visited[0] = true;
  while (!all_created_matched() && (now_us() - started) / 1000 < kMatchTimeoutMs) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  const bool matched = all_created_matched();
  std::printf("F3R stage=ready matched=%d ready_ms=%" PRId64 " pubs=%d heap_free=%" PRIu32 POSIX_MEM_FMT "\n",
              matched ? 1 : 0, (now_us() - started) / 1000, at_start,
              static_cast<uint32_t>(esp_get_free_heap_size()) POSIX_MEM_ARGS);
#if defined(MROS2_OP_PROFILE) && MROS2_OP_PROFILE
  rtps::prof::windowStart();
#endif
  vTaskDelay(pdMS_TO_TICKS(kSettleMs));

  const int ticks_per_switch = static_cast<int>(kSwitchMs / kPeriodMs);
  const int total_ticks = ticks_per_switch * (kSwitches + 1);
  int role = 0, nsw = 0, rejected = 0, pending_idx = -1, pending_created = 0;
  int64_t pending_since = 0;
  TickType_t wake = xTaskGetTickCount();
  const int prefetch_ticks = static_cast<int>(kPrefetchMs / kPeriodMs);
  static RoleSequence sequence;
  int true_next = sequence.next(role);
  int guess = -1;
  bool planned[kRoles] = {};
  bool plan_done = false;
  for (int seq = 1; seq <= total_ticks; ++seq) {
    g_seqNow = seq;
    if (kLapep) {
      observe_matches(seq);
      const uint32_t dRel = g_matchLat.p90(0), dBe = g_matchLat.p90(1);
      uint32_t lead = (dRel > dBe ? dRel : dBe) + kPeriodMs;
      if (lead > kSwitchMs - kPeriodMs) lead = kSwitchMs - kPeriodMs;
      const int ticks_left = ticks_per_switch - (seq - 1) % ticks_per_switch;
      if (!plan_done && (seq - 1) % ticks_per_switch != 0 &&
          static_cast<uint32_t>(ticks_left) * kPeriodMs <= lead) {
        plan_done = true;
        int order[kRoles], n = 0;
        for (int r = 0; r < kRoles; ++r) {
          if (r != role) order[n++] = r;
        }
        for (int i = 1; i < n; ++i)  // sort by score, highest first
          for (int j = i; j > 0 && lapep_score(role, order[j]) > lapep_score(role, order[j - 1]); --j) {
            const int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
          }
        for (bool &p : planned) p = false;
        std::string warm;
        int made = 0;
        for (int i = 0; i < n && i < kSlots - 1; ++i) {
          const int r = order[i];
          made += ensure_publisher(r, role, seq, role, false) ? 1 : 0;
          if (!g_created[r]) break;  // lazy fallback: lower scores would not win either
          planned[r] = true;
          g_lastUse[r] = seq;
          warm += (warm.empty() ? "r" : ",r") + std::to_string(r);
        }
        std::printf("F3R plan seq=%d from=r%d lead_ms=%" PRIu32 " d_rel=%" PRIu32 " d_be=%" PRIu32
                    " n_rel=%d n_be=%d top=r%d p_top=%.2f warm=%s created=%d\n",
                    seq, role, lead, dRel, dBe, g_matchLat.samples(0), g_matchLat.samples(1),
                    order[0], static_cast<double>(g_predictor.prob(role, order[0])),
                    warm.empty() ? "-" : warm.c_str(), made);
      }
    }
    if (kPrefetch && prefetch_ticks > 0 &&
        (seq - 1) % ticks_per_switch == ticks_per_switch - prefetch_ticks) {
      int conf = 100;
      guess = F3B_PREDICT == 0   ? (role + 1) % kRoles
              : F3B_PREDICT == 2 ? true_next
                                 : g_predictor.predict(role, &conf);
      if (guess >= 0) {
        std::printf("F3R predict seq=%d from=r%d to=r%d conf=%d\n", seq, role, guess, conf);
      }
      if (guess >= 0 && guess != role) {
        const int64_t t0 = now_us();
        if (ensure_publisher(guess, role, seq)) {
          std::printf("F3R prefetch seq=%d role=r%d op_us=%" PRId64 "\n", seq, guess,
                      now_us() - t0);
        }
        g_lastUse[guess] = seq;  // a prediction counts as a use (keeps it warm)
      }
    }
    if ((seq - 1) % ticks_per_switch == 0 && seq > 1) {
      if (pending_idx >= 0) {
        std::printf("F3R match idx=%d created=%d match_ms=\n", pending_idx, pending_created);
      }
      const int to = true_next;
      const int predicted = kLapep ? (plan_done ? (planned[to] ? 1 : 0) : -1)
                            : (!kPrefetch || guess < 0 ? -1 : (guess == to ? 1 : 0));
      g_predictor.observe(role, to);
      true_next = sequence.next(to);
      guess = -1;
      plan_done = false;
      const int64_t t0 = now_us();
      const bool create = ensure_publisher(to, role, seq, to, true);
      const int first_visit = visited[to] ? 0 : 1;
      visited[to] = true;
      std::printf("F3R switch idx=%d first_seq=%d from=r%d to=r%d created=%d first_visit=%d"
                  " op_us=%" PRId64 " predicted=%d\n",
                  nsw, seq, role, to, create ? 1 : 0, first_visit, now_us() - t0, predicted);
      pending_idx = nsw++;
      pending_created = create ? 1 : 0;
      pending_since = t0;
      role = to;
      if (kConfirmMs > 0) {
        // Remote-confirmed first send: hold the first sample of the new role
        // until the host acknowledged its SEDP announcement (bounded wait).
        const int64_t c0 = now_us();
        const bool was = g_pubs[to].remote_confirmed();
        while (!g_pubs[to].remote_confirmed() && (now_us() - c0) / 1000 < kConfirmMs) {
          vTaskDelay(pdMS_TO_TICKS(1));
        }
        std::printf("F3R confirm idx=%d already=%d ok=%d wait_ms=%.1f\n", pending_idx, was ? 1 : 0,
                    g_pubs[to].remote_confirmed() ? 1 : 0, (now_us() - c0) / 1000.0);
      }
    }
    if (pending_idx >= 0 && g_pubs[role].matched_reader_count() > 0) {
      std::printf("F3R match idx=%d created=%d match_ms=%.1f\n", pending_idx, pending_created,
                  (now_us() - pending_since) / 1000.0);
      pending_idx = -1;
    }
    g_lastUse[role] = seq;
    std_msgs::msg::String msg;
    msg.data = std::to_string(seq) + " " + std::to_string(now_us() * 1000) + " " +
               std::to_string(role);
    if (!g_pubs[role].publish(msg)) {
      ++rejected;
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(kPeriodMs));
  }
  if (pending_idx >= 0) {
    std::printf("F3R match idx=%d created=%d match_ms=\n", pending_idx, pending_created);
  }
  vTaskDelay(pdMS_TO_TICKS(kDrainMs));
  int live = 0;
  for (bool c : g_created) {
    live += c ? 1 : 0;
  }
#if defined(MROS2_OP_PROFILE) && MROS2_OP_PROFILE
  rtps::prof::windowDump("f3r");
#endif
  std::printf("F3R stage=done total_seq=%d publish_rejected=%d pubs_end=%d evictions=%d heap_free=%" PRIu32
              " heap_min=%" PRIu32 POSIX_MEM_FMT "\n",
              total_ticks, rejected, live, g_evictions,
              static_cast<uint32_t>(esp_get_free_heap_size()),
              static_cast<uint32_t>(esp_get_minimum_free_heap_size()) POSIX_MEM_ARGS);
  std::fflush(stdout);
  vTaskDelete(nullptr);
}

}  // namespace

extern "C" void app_main(void)
{
  std::printf("F3R stage=start roles=%d period_ms=%" PRIu32 " mode=%s switches=%d switch_ms=%" PRIu32
              " seq=%d seq_p=%d seed=%d predict=%d lapep_v=%d\n",
              kRoles, kPeriodMs,
              kPrematched ? "prematched" : (kLapep ? "lapep" : (kPrefetch ? (F3B_MODE == 3 ? "slots" : "prefetch") : "lazy_keep")), kSwitches,
              kSwitchMs, F3B_SEQ, F3B_SEQ_P, F3B_SEED, F3B_PREDICT, F3B_LAPEP_V);
  if (!mros2_platform_network_connect()) {
    std::printf("F3R stage=network_failed\n");
    return;
  }
  mros2::init(0, nullptr);
  static mros2::Node node = mros2::Node::create_node("f3_role_switch");
  g_node = &node;
  if (xTaskCreate(role_task, "F3Role", 8192, nullptr, 20, nullptr) != pdPASS) {
    std::printf("F3R stage=task_create_failed\n");
  }
  for (;;) {
    mros2::spin();
  }
}
