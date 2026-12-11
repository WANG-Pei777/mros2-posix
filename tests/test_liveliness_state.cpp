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
  check(!rtps::livelinessAssertionDue(true, 0, 1000, 249),
        "no assertion before a quarter of the lease");
  check(rtps::livelinessAssertionDue(true, 0, 1000, 250),
        "assertion due at a quarter of the lease");
  check(!rtps::livelinessAssertionDue(true, 0xFFFFFF00u, 1000, 0xFFFFFFF0u) &&
            rtps::livelinessAssertionDue(true, 0xFFFFFF00u, 1000, 0x10),
        "assertion schedule survives millisecond wraparound");
  check(rtps::livelinessAssertionPeriodMs(2) == 1 &&
            rtps::livelinessAssertionPeriodMs(3) == 1,
        "a very short lease is still asserted every millisecond");

  // Lease applied to one matched Writer.
  check(rtps::writerLeaseMs(0, 500) == 0,
        "a Reader without a lease monitors no Writer");
  check(rtps::writerLeaseMs(2000, 500) == 500,
        "a Writer is lost when its own shorter offered lease runs out");
  check(rtps::writerLeaseMs(2000, 0) == 2000,
        "an infinite or unknown offer falls back to the requested lease");
  check(rtps::writerLeaseMs(2000, 3000) == 2000,
        "an offer longer than requested never extends the lease");
  {
    // Two Writers with different offers: one shared clock, separate leases.
    rtps::WriterLivelinessState fast;
    rtps::WriterLivelinessState slow;
    fast.assertAt(1000);
    slow.assertAt(1000);
    check(fast.update(rtps::writerLeaseMs(2000, 500), 1600) ==
                  LivelinessTransition::LOST &&
              slow.update(rtps::writerLeaseMs(2000, 1500), 1600) ==
                  LivelinessTransition::NONE,
          "each Writer expires on its own offered lease");
  }

  // Which HEARTBEATs assert a Writer.
  check(rtps::heartbeatAssertsWriter(false, 0),
        "a plain HEARTBEAT asserts an AUTOMATIC Writer");
  check(!rtps::heartbeatAssertsWriter(false, 1) &&
            !rtps::heartbeatAssertsWriter(false, 2),
        "a plain HEARTBEAT does not assert a MANUAL_BY_* Writer");
  check(rtps::heartbeatAssertsWriter(true, 1) &&
            rtps::heartbeatAssertsWriter(true, 2),
        "a HEARTBEAT with the liveliness flag asserts a MANUAL_BY_* Writer");

  std::printf("Liveliness state: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
