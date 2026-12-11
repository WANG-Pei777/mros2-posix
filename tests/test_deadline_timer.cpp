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
    check(!timer.poll(1240, kPeriod), "the restarted period is respected");
    check(timer.poll(1250, kPeriod) && timer.missedCount() == 2,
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
    check(!timer.poll(1499, kPeriod) && timer.missedCount() == 4,
          "the next deadline stays on the period grid");
    check(timer.poll(1500, kPeriod) && timer.missedCount() == 5,
          "the following period is counted when it runs out");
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
