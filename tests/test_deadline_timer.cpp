/* Host tests for rtps::DeadlineTimer, the Deadline QoS state shared by
 * StatefulReader and StatefulWriter. */

#include "rtps/entities/DeadlineTimer.h"

#include <cstdio>

namespace {

int total = 0;
int failed = 0;

void check(bool condition, const char *label) {
  ++total;
  if (condition) {
    std::printf("[PASS] %s\n", label);
  } else {
    ++failed;
    std::printf("[FAIL] %s\n", label);
  }
}

constexpr uint32_t kPeriod = 100;

}  // namespace

int main() {
  {
    rtps::DeadlineTimer timer;
    check(!timer.poll(1000, kPeriod) && timer.missedCount() == 0,
          "no deadline is missed before the first sample");
    timer.onSample(1000, kPeriod);
    check(!timer.poll(1099, kPeriod) && timer.missedCount() == 0,
          "a sample inside the period misses nothing");
  }
  {
    // A late sample arrives before the deadline monitor has polled.
    rtps::DeadlineTimer timer;
    timer.onSample(1000, kPeriod);
    timer.onSample(1150, kPeriod);
    check(timer.missedCount() == 1,
          "a late sample still counts the deadline it missed");
    check(timer.poll(1160, kPeriod),
          "the next monitor check reports the miss counted by the sample");
    check(!timer.poll(1170, kPeriod) && timer.missedCount() == 1,
          "the miss is reported only once");
  }
  {
    rtps::DeadlineTimer timer;
    timer.onSample(1000, kPeriod);
    timer.onSample(1350, kPeriod);
    check(timer.missedCount() == 3,
          "a sample after three empty periods counts three misses");
  }
  {
    rtps::DeadlineTimer timer;
    timer.onSample(1000, kPeriod);
    check(timer.poll(1120, kPeriod) && timer.missedCount() == 1,
          "the monitor counts a period that ran out");
    timer.onSample(1150, kPeriod);
    check(timer.missedCount() == 1,
          "a sample does not count again a miss the monitor already counted");
    check(!timer.poll(1250, kPeriod), "the restarted period is respected");
    check(timer.poll(1251, kPeriod) && timer.missedCount() == 2,
          "the restarted period runs out 100 ms after the sample");
  }
  {
    rtps::DeadlineTimer timer;
    timer.onSample(UINT32_MAX - 50, kPeriod);
    timer.onSample(80, kPeriod);
    check(timer.missedCount() == 1,
          "missed periods are counted across the millisecond wrap");
  }
  {
    // The monitor was late by several periods: one poll counts all of them,
    // and the next deadline stays on the original period grid.
    rtps::DeadlineTimer timer;
    timer.onSample(1000, kPeriod);
    check(timer.poll(1450, kPeriod) && timer.missedCount() == 4,
          "one late poll counts every period that ran out");
    check(!timer.poll(1500, kPeriod) && timer.missedCount() == 4,
          "the next deadline stays on the period grid");
    check(timer.poll(1501, kPeriod) && timer.missedCount() == 5,
          "the following period is counted when it runs out");
  }
  {
    // Second sample at 99, 100 and 101 ms after the first, no poll between.
    const uint32_t offsets[] = {99, 100, 101};
    const uint32_t expected[] = {0, 0, 1};
    bool allMatch = true;
    for (int i = 0; i < 3; ++i) {
      rtps::DeadlineTimer timer;
      timer.onSample(0, kPeriod);
      timer.onSample(offsets[i], kPeriod);
      allMatch = allMatch && timer.missedCount() == expected[i];
    }
    check(allMatch, "a sample exactly at the deadline is on time");
  }
  {
    // A publisher updating exactly every period, with the monitor polling
    // at the same millisecond as each sample, before and after it.
    rtps::DeadlineTimer timer;
    bool reported = false;
    for (uint32_t now = 0; now <= 100 * kPeriod; now += kPeriod) {
      reported = timer.poll(now, kPeriod) || reported;
      timer.onSample(now, kPeriod);
      reported = timer.poll(now, kPeriod) || reported;
    }
    check(!reported && timer.missedCount() == 0,
          "updates exactly every period never miss the deadline");
  }
  {
    constexpr uint32_t kThirtyDaysMs = 30U * 24U * 60U * 60U * 1000U;
    rtps::DeadlineTimer timer;
    timer.onSample(5, kThirtyDaysMs);
    check(!timer.poll(6, kThirtyDaysMs) && timer.missedCount() == 0,
          "a 30-day deadline is not missed 1 ms after the first sample");
    // Poll every 10 days until the deadline.
    for (uint32_t day = 10; day < 30; day += 10) {
      timer.poll(5 + day * 24U * 60U * 60U * 1000U, kThirtyDaysMs);
    }
    check(!timer.poll(5 + kThirtyDaysMs, kThirtyDaysMs) &&
              timer.missedCount() == 0,
          "a 30-day deadline is on time at exactly 30 days");
    check(timer.poll(6 + kThirtyDaysMs, kThirtyDaysMs) &&
              timer.missedCount() == 1,
          "a 30-day deadline is missed just after 30 days");
  }
  {
    // The longest period the API accepts, started just before the clock wraps.
    rtps::DeadlineTimer timer;
    const uint32_t start = UINT32_MAX - 10;
    timer.onSample(start, UINT32_MAX);
    uint32_t now = start;
    bool reported = false;
    for (int i = 0; i < 4; ++i) {
      now += 1000000000U;
      reported = timer.poll(now, UINT32_MAX) || reported;
    }
    check(!reported, "the longest deadline is not missed before it runs out");
    now = start + UINT32_MAX;
    check(!timer.poll(now, UINT32_MAX) && timer.poll(now + 1, UINT32_MAX) &&
              timer.missedCount() == 1,
          "the longest deadline runs out after its period across the wrap");
  }
  {
    rtps::DeadlineTimer timer;
    timer.onSample(1000, 0);
    check(!timer.poll(5000, 0) && timer.missedCount() == 0,
          "a zero period disables the deadline");
  }

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
