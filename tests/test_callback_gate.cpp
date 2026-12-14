/* shutdown() closes mros2::CallbackGate: it must return only after every
 * subscription callback already running has finished, and no callback may
 * start afterwards. Two subscriptions run their callbacks on their own
 * threads, as two Readers do; clearing the single sub_ptr covered only one. */

#include "mros2/callback_gate.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace
{

int total = 0;
int failed = 0;

void check(bool condition, const char *label)
{
  ++total;
  if (!condition) {
    ++failed;
  }
  std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
}

void sleepOneTick()
{
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

template <class Condition>
bool waitFor(Condition condition)
{
  for (int i = 0; i < 2000; ++i) {
    if (condition()) {
      return true;
    }
    sleepOneTick();
  }
  return false;
}

// One subscription: its callback runs until released.
struct Subscription
{
  std::atomic<bool> inCallback{false};
  std::atomic<bool> release{false};
  std::atomic<bool> stateReleased{false};
  std::atomic<bool> usedAfterRelease{false};

  void deliver(mros2::CallbackGate &gate)
  {
    mros2::CallbackGateScope scope(gate);
    if (!scope.entered()) {
      return;
    }
    inCallback = true;
    while (!release.load()) {
      sleepOneTick();
    }
    // The application frees its state once shutdown() returns.
    if (stateReleased.load()) {
      usedAfterRelease = true;
    }
    inCallback = false;
  }
};

void testShutdownWaitsForEverySubscription()
{
  mros2::CallbackGate gate;
  Subscription first;
  Subscription second;
  std::thread readerA([&] { first.deliver(gate); });
  std::thread readerB([&] { second.deliver(gate); });
  check(waitFor([&] { return first.inCallback && second.inCallback; }),
        "both subscription callbacks are running");

  std::atomic<bool> shutdownReturned{false};
  std::thread shutdown([&] {
    gate.close(sleepOneTick);
    shutdownReturned = true;
    first.stateReleased = true;
    second.stateReleased = true;
  });

  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  check(!shutdownReturned, "shutdown waits while both callbacks run");

  first.release = true;
  check(waitFor([&] { return !first.inCallback; }), "first callback returns");
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  check(!shutdownReturned, "shutdown still waits for the second subscription");

  second.release = true;
  shutdown.join();
  readerA.join();
  readerB.join();
  check(shutdownReturned, "shutdown returns after both callbacks finish");
  check(!first.usedAfterRelease && !second.usedAfterRelease,
        "no callback runs after its state is released");

  Subscription late;
  late.release = true;
  std::thread readerC([&] { late.deliver(gate); });
  readerC.join();
  check(!late.inCallback && !gate.enter(),
        "no callback starts after shutdown");
}

void testShutdownFromInsideCallback()
{
  mros2::CallbackGate gate;
  std::atomic<bool> returned{false};
  std::thread reader([&] {
    mros2::CallbackGateScope scope(gate);
    if (scope.entered()) {
      gate.close(sleepOneTick);
      returned = true;
    }
  });
  const bool done = waitFor([&] { return returned.load(); });
  check(done, "shutdown called from a callback returns");
  reader.join();
}

void testReopen()
{
  mros2::CallbackGate gate;
  gate.close(sleepOneTick);
  gate.open();
  mros2::CallbackGateScope scope(gate);
  check(scope.entered(), "a new node opens the gate again");
}

} // namespace

int main()
{
  testShutdownWaitsForEverySubscription();
  testShutdownFromInsideCallback();
  testReopen();
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
