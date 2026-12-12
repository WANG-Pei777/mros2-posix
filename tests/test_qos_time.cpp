#include <cstdint>
#include <iostream>

#include "rtps/entities/QosTime.h"

namespace {
int passed = 0;
int failed = 0;

void expect(bool condition, const char *name) {
  if (condition) {
    ++passed;
    std::cout << "[PASS] " << name << '\n';
  } else {
    ++failed;
    std::cout << "[FAIL] " << name << '\n';
  }
}
} // namespace

int main() {
  expect(rtps::qosDurationToMs(0x7fffffff, 0xffffffff) == 0,
         "DURATION_INFINITE is no lease (0)");
  expect(rtps::qosDurationToMs(2, 0) == 2000, "whole seconds convert");
  expect(rtps::qosDurationToMs(0, rtps::rtpsFractionFromMilliseconds(50)) == 50 &&
             rtps::qosDurationToMs(1, rtps::rtpsFractionFromMilliseconds(500)) ==
                 1500 &&
             rtps::qosDurationToMs(0, rtps::rtpsFractionFromMilliseconds(999)) ==
                 999,
         "an RTPS fraction from milliseconds converts back exactly");
  expect(rtps::qosDurationToMs(4294967, 0) == 0,
         "a duration that does not fit in milliseconds is treated as infinite");
  expect(rtps::rtpsFractionFromMilliseconds(0) == 0,
         "zero milliseconds has zero RTPS fraction");
  expect(rtps::rtpsFractionFromMilliseconds(50) == 214748365,
         "50ms rounds to the Fast DDS RTPS fraction");
  expect(rtps::rtpsFractionFromMilliseconds(100) == 429496730,
         "100ms rounds to the Fast DDS RTPS fraction");
  expect(rtps::rtpsFractionFromMilliseconds(500) == 2147483648U,
         "500ms has an exact half-second RTPS fraction");
  expect(rtps::rtpsFractionFromMilliseconds(1000) == 0,
         "whole seconds have zero RTPS fraction");

  expect(rtps::deadlineMissedPeriods(99, 100) == 0,
         "a sample before the deadline is on time");
  expect(rtps::deadlineMissedPeriods(100, 100) == 0,
         "a sample exactly at the deadline is on time");
  expect(rtps::deadlineMissedPeriods(101, 100) == 1,
         "the deadline is missed once the time is past it");
  expect(rtps::deadlineMissedPeriods(200, 100) == 1 &&
             rtps::deadlineMissedPeriods(201, 100) == 2,
         "every later deadline is also on time at its exact boundary");
  expect(rtps::deadlineMissedPeriods(1000, 0) == 0,
         "disabled deadline never reports a miss");
  constexpr uint32_t kThirtyDaysMs = 30U * 24U * 60U * 60U * 1000U;
  expect(rtps::deadlineMissedPeriods(1, kThirtyDaysMs) == 0 &&
             rtps::deadlineMissedPeriods(kThirtyDaysMs, kThirtyDaysMs) == 0 &&
             rtps::deadlineMissedPeriods(uint64_t{kThirtyDaysMs} + 1,
                                         kThirtyDaysMs) == 1,
         "a 30-day deadline runs out only after 30 days");
  expect(rtps::deadlineMissedPeriods(UINT32_MAX, UINT32_MAX) == 0 &&
             rtps::deadlineMissedPeriods(uint64_t{UINT32_MAX} + 1,
                                         UINT32_MAX) == 1,
         "the longest millisecond deadline runs out after its period");

  expect(rtps::qosLeaseAlive(100, 50, 149),
         "liveliness remains alive before lease boundary");
  expect(!rtps::qosLeaseAlive(100, 50, 150),
         "liveliness is lost at lease boundary");
  expect(rtps::qosLeaseAlive(UINT32_MAX - 9, 20, 5),
         "liveliness age survives clock wrap");
  expect(!rtps::qosLeaseAlive(UINT32_MAX - 9, 20, 10),
         "wrapped liveliness reaches lease boundary");
  expect(rtps::qosLeaseAlive(100, 0, 100000),
         "infinite lease remains alive");

  std::cout << "QoS time tests: " << passed << " passed, " << failed
            << " failed\n";
  return failed == 0 ? 0 : 1;
}
