/* mros2::shutdown() with the real mros2.cpp and embeddedRTPS.
 *
 * Two subscriptions are active: shutdown() must wait for a callback that is
 * already running and keep both from running afterwards, together with the
 * QoS event callbacks and the publishers. Creating an endpoint after
 * shutdown() gives an inactive endpoint.
 *
 * create_node() opens the callback gate again. A second node cannot be
 * created on the shipped configurations (one participant), so the test
 * reopens the gate as create_node() does and checks that the endpoints of
 * the shut-down node stay inactive.
 *
 * A publisher whose message header reports no size (an older generator)
 * publishes nothing, so it cannot write past the inline buffer. Neither
 * does a header with a real size but no serializeRawTo(), whose copyToBuf()
 * cannot be bounded.
 * A header with serializeRawTo() whose calcTotalSize() disagrees with what
 * it writes gets the room the buffer really has and publishes nothing.
 *
 * Samples and QoS events are handed to the callbacks the Readers hold, as a
 * Reader does when a sample or a missed deadline arrives. lwIP runs on the
 * host (support/host_lwip.cpp); nothing is sent on a network.
 */

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#define private public
#define protected public
#include "rtps/entities/StatefulReader.h"
#include "rtps/entities/StatelessReader.h"
#include "mros2.h"
#undef private
#undef protected

#include "cmsis_os.h"
#include "host_lwip.h"
#include "mros2/callback_gate.h"
#include "std_msgs/msg/int32.hpp"
#include "legacy_message.hpp"

int test_msgs::msg::LegacyMessage::copyCalls = 0;
#include "unbounded_message.hpp"
int test_msgs::msg::Unbounded::copyCalls = 0;
#include "underreport_message.hpp"
uint32_t test_msgs::msg::Underreport::capacitySeen = 0;

namespace mros2 {
// The state create_node() sets after creating a participant.
extern CallbackGate application_callback_gate;
extern std::atomic<bool> completeNodeInit;
}  // namespace mros2

using host_lwip::sleepMs;
using Msg = std_msgs::msg::Int32;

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

// ---- application callbacks ----

std::atomic<int> callsA{0};
std::atomic<int> callsB{0};
std::atomic<int> deadlineEvents{0};

// While holdA is set, callback A stays inside until releaseA is set.
std::atomic<bool> holdA{false};
std::atomic<bool> insideA{false};
std::atomic<bool> releaseA{false};

void callbackA(Msg *) {
  ++callsA;
  if (holdA.load()) {
    insideA = true;
    while (!releaseA.load()) {
      sleepMs(1);
    }
    insideA = false;
  }
}

void callbackB(Msg *) { ++callsB; }

void onDeadlineMissed(void *) { ++deadlineEvents; }

// ---- delivery as a Reader does it ----

// An Int32 sample: little-endian CDR encapsulation, then the value.
const uint8_t kSample[8] = {0x00, 0x01, 0x00, 0x00, 0x2a, 0x00, 0x00, 0x00};

void deliver(const mros2::Subscriber &sub) {
  rtps::Guid_t writer{};
  rtps::ReaderCacheChange change(rtps::ChangeKind_t::ALIVE, writer, {0, 1},
                                 kSample, sizeof(kSample));
  rtps::ddsReaderCallback_fp callback = nullptr;
  void *callee = nullptr;
  if (auto *reader = dynamic_cast<rtps::StatefulReader *>(sub.reader_)) {
    callback = reader->m_callback;
    callee = reader->m_callee;
  } else if (auto *reader =
                 dynamic_cast<rtps::StatelessReader *>(sub.reader_)) {
    callback = reader->m_callback;
    callee = reader->m_callee;
  }
  if (callback != nullptr) {
    callback(callee, change);
  }
}

// The callback a Reliable Reader calls on a missed deadline.
void missDeadline(const mros2::Subscriber &sub) {
  auto *reader = dynamic_cast<rtps::StatefulReader *>(sub.reader_);
  if (reader != nullptr && reader->m_deadlineMissedCb != nullptr) {
    reader->m_deadlineMissedCb(reader->m_deadlineMissedArg);
  }
}

struct Counts {
  int a;
  int b;
  int events;
};

Counts counts() { return {callsA.load(), callsB.load(), deadlineEvents.load()}; }

bool unchanged(const Counts &before) {
  const Counts now = counts();
  return now.a == before.a && now.b == before.b && now.events == before.events;
}

void deliverAll(const mros2::Subscriber &a, const mros2::Subscriber &b) {
  deliver(a);
  deliver(b);
  missDeadline(a);
}

}  // namespace

// ---- CMSIS functions mros2.cpp calls (osDelay is in host_lwip.cpp) ----

extern "C" {
void MX_LWIP_Init(void) {}

osThreadId_t osThreadNew(osThreadFunc_t func, void *argument,
                         const osThreadAttr_t *) {
  std::thread(func, argument).detach();
  static int handle;
  return &handle;
}

osStatus_t osThreadTerminate(osThreadId_t) { return osOK; }

osMessageQueueId_t osMessageQueueNew(uint32_t, uint32_t,
                                     const osMessageQueueAttr_t *) {
  static int queue;
  return &queue;
}

osStatus_t osMessageQueueGet(osMessageQueueId_t, void *, uint8_t *,
                             uint32_t) {
  return osErrorResource;
}
}  // extern "C"

int main() {
  mros2::init(0, nullptr);
  mros2::Node node = mros2::Node::create_node("shutdown_test");

  // Subscription B first: the QoS event registration below applies to the
  // subscription created last, the Reliable subscription A.
  mros2::Subscriber subB = node.create_subscription<Msg>(
      "shutdown_b", mros2::QoSProfile::best_effort(), callbackB);
  mros2::Subscriber subA = node.create_subscription<Msg>(
      "shutdown_a", mros2::QoSProfile::reliable(), callbackA);
  mros2::Publisher pub =
      node.create_publisher<Msg>("shutdown_out", mros2::QoSProfile::reliable());
  check(subA.reader_ != nullptr && subB.reader_ != nullptr &&
            pub.writer_ != nullptr,
        "two subscriptions and a publisher are created");
  check(mros2::register_subscriber_deadline_missed_callback(onDeadlineMissed,
                                                            nullptr),
        "a deadline callback is registered on subscription A");

  // Before shutdown(): everything is delivered.
  deliverAll(subA, subB);
  check(callsA == 1 && callsB == 1 && deadlineEvents == 1,
        "before shutdown(): both subscriptions and the QoS event run");
  Msg msg;
  msg.data = 42;
  check(pub.publish(msg), "before shutdown(): publish() succeeds");

  // A header from an older generator reports no size: publish() writes
  // nothing and returns false, so its 200 bytes never reach the 100-byte
  // inline buffer.
  mros2::Publisher legacyPub = node.create_publisher<
      test_msgs::msg::LegacyMessage>("shutdown_legacy",
                                     mros2::QoSProfile::reliable());
  test_msgs::msg::LegacyMessage legacy;
  const bool legacyPublished = legacyPub.publish(legacy);
  check(legacyPub.writer_ != nullptr && !legacyPublished &&
            test_msgs::msg::LegacyMessage::copyCalls == 0,
        "a header that reports no size: publish() writes nothing");

  // A header with a real size but no serializeRawTo(): its copyToBuf()
  // cannot be bounded, so publish() does not call it.
  mros2::Publisher unboundedPub = node.create_publisher<
      test_msgs::msg::Unbounded>("shutdown_unbounded",
                                 mros2::QoSProfile::reliable());
  test_msgs::msg::Unbounded unbounded;
  check(unboundedPub.writer_ != nullptr && !unboundedPub.publish(unbounded) &&
            test_msgs::msg::Unbounded::copyCalls == 0,
        "a header without serializeRawTo(): publish() writes nothing");

  // calcTotalSize() disagrees with what serializeRawTo() writes: publish()
  // passes the room the buffer has, and publishes nothing, without stopping
  // the program.
  mros2::Publisher wrongPub = node.create_publisher<
      test_msgs::msg::Underreport>("shutdown_wrong",
                                   mros2::QoSProfile::reliable());
  test_msgs::msg::Underreport wrong;
  wrong.reportedSize = 20;
  wrong.payload.assign(200, 0x33);
  test_msgs::msg::Underreport::capacitySeen = 0;
  check(!wrongPub.publish(wrong) &&
            test_msgs::msg::Underreport::capacitySeen == 96,
        "reports 20 bytes, needs 204: refused within the 96-byte inline room");
  wrong.reportedSize = 204;
  wrong.payload.assign(400, 0x33);
  test_msgs::msg::Underreport::capacitySeen = 0;
  check(!wrongPub.publish(wrong) &&
            test_msgs::msg::Underreport::capacitySeen == 200,
        "reports 204 bytes, needs 404: refused within its 200-byte buffer");
  wrong.reportedSize = 40;
  wrong.payload.assign(20, 0x33);
  check(!wrongPub.publish(wrong),
        "reports 40 bytes, writes 20: nothing is published");
  wrong.reportedSize = 24;
  check(wrongPub.publish(wrong),
        "reports 24 bytes, writes 20 + 4: published");
  wrong.reportedSize = 4;
  wrong.payload.clear();
  check(!wrongPub.publish(wrong),
        "no payload (a type with no fields): nothing is published");

  // shutdown() while callback A is running.
  holdA = true;
  std::thread readerA([&] { deliver(subA); });
  while (!insideA.load()) {
    sleepMs(1);
  }
  std::atomic<bool> shutdownReturned{false};
  std::thread app([&] {
    mros2::shutdown();
    shutdownReturned = true;
  });
  sleepMs(200);
  check(!shutdownReturned.load(),
        "shutdown() waits while callback A is running");
  releaseA = true;
  readerA.join();
  app.join();
  check(shutdownReturned.load() && !insideA.load(),
        "shutdown() returns once callback A has finished");
  holdA = false;

  // After shutdown(): nothing runs and nothing is published.
  Counts before = counts();
  deliverAll(subA, subB);
  check(unchanged(before),
        "after shutdown(): neither subscription nor the QoS event runs");
  check(!pub.publish(msg), "after shutdown(): publish() returns false");

  mros2::Subscriber late = node.create_subscription<Msg>(
      "shutdown_late", mros2::QoSProfile::reliable(), callbackB);
  mros2::Publisher latePub =
      node.create_publisher<Msg>("shutdown_late_out", mros2::QoSProfile());
  check(late.reader_ == nullptr && !late.matched(),
        "after shutdown(): a new subscription is inactive");
  check(latePub.writer_ == nullptr && !latePub.publish(msg),
        "after shutdown(): a new publisher publishes nothing");

  // The gate opens again as create_node() opens it for a new node: the
  // endpoints of the shut-down node stay inactive.
  mros2::application_callback_gate.open();
  mros2::completeNodeInit = true;
  before = counts();
  deliverAll(subA, subB);
  check(unchanged(before),
        "gate reopened: callbacks of the shut-down node stay inactive");
  check(!pub.publish(msg),
        "gate reopened: a publisher of the shut-down node stays inactive");

  std::printf("Results: %d/%d passed\n", total - failed, total);
  std::fflush(stdout);
  // The mros2 init task and the Domain tasks never end: leave without
  // running static destructors under them.
  std::_Exit(failed == 0 ? 0 : 1);
}
