/* Host-side Liveliness transition-state tests. */

#include "rtps/entities/LivelinessState.h"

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

}  // namespace

int main() {
  using rtps::LivelinessTransition;
  check(rtps::evaluateLivelinessTransition(true, false, false, false, false) ==
            LivelinessTransition::NONE,
        "startup before first activity emits no transition");
  check(rtps::evaluateLivelinessTransition(true, true, true, true, true) ==
            LivelinessTransition::NONE,
        "an alive writer before the lease boundary emits no transition");
  check(rtps::evaluateLivelinessTransition(true, true, true, true, false) ==
            LivelinessTransition::LOST,
        "alive-to-dead crossing emits one lost transition");
  check(rtps::evaluateLivelinessTransition(true, true, true, false, false) ==
            LivelinessTransition::NONE,
        "repeated outage checks emit no duplicate lost transition");
  check(rtps::evaluateLivelinessTransition(true, true, true, false, true) ==
            LivelinessTransition::RECOVERED,
        "first post-outage activity emits one recovered transition");
  check(rtps::evaluateLivelinessTransition(false, true, true, true, false) ==
            LivelinessTransition::NONE,
        "an infinite lease disables liveliness transitions");

  // Per-Writer leases: activity of one Writer never keeps another alive.
  {
    const uint32_t lease = 1000;
    rtps::WriterLivelinessState writerA;
    rtps::WriterLivelinessState writerB;
    check(!writerA.isAlive(lease, 0),
          "a Writer with no activity is not alive");
    writerA.assertAt(0);
    writerB.assertAt(0);
    check(writerA.update(lease, 100) == LivelinessTransition::NONE,
          "first assertion starts tracking without a transition");
    for (uint32_t now = 500; now <= 3000; now += 500) {
      writerB.assertAt(now);
    }
    check(writerA.update(lease, 3000) == LivelinessTransition::LOST,
          "silent Writer A is lost while Writer B stays active");
    check(writerB.update(lease, 3000) == LivelinessTransition::NONE &&
              writerB.isAlive(lease, 3000),
          "active Writer B stays alive");
    check(writerA.update(lease, 3500) == LivelinessTransition::NONE,
          "a lost Writer is reported once");
    writerA.assertAt(3600);
    check(writerA.update(lease, 3600) == LivelinessTransition::RECOVERED,
          "Writer A recovers on its own next assertion");
  }

  // Lease-driven wire assertion schedule.
  check(!rtps::livelinessAssertionDue(false, 0, 0, 100),
        "an infinite lease never asserts on the wire");
  check(rtps::livelinessAssertionDue(false, 0, 1000, 0),
        "a finite lease asserts immediately the first time");
  check(!rtps::livelinessAssertionDue(true, 0, 1000, 499),
        "no assertion before half the lease");
  check(rtps::livelinessAssertionDue(true, 0, 1000, 500),
        "assertion due at half the lease");
  check(rtps::livelinessAssertionDue(true, 0xFFFFFF00u, 1000, 0x100),
        "assertion schedule survives millisecond wraparound");

  std::printf("Liveliness state: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
