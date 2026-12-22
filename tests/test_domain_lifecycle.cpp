/* Host tests for the Domain task lifecycle, the HEARTBEAT that follows a
 * ParticipantMessage assertion, and the payload check a Reader runs before
 * an mros2 subscription callback.
 *
 * The real Domain, ThreadPool, UdpDriver, Participant, SPDP and SEDP sources
 * are built against the lwip-posix headers. This file supplies the lwIP
 * functions they call: tasks run on std::thread and can be made to fail by
 * name, and every UDP datagram is captured instead of sent.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#define private public
#define protected public
#include "rtps/entities/Domain.h"
#include "rtps/entities/Participant.h"
#include "rtps/entities/Writer.h"
#include "rtps/messages/ParticipantMessage.h"
#undef private
#undef protected

// mros2's payload check for a subscription, run by the real Reader.
namespace message_traits {
template <class T>
struct TypeName {
  static const char *value();
};
}  // namespace message_traits
#include "mros2/message_decode.h"
#include "std_msgs/msg/int32.hpp"

#include "lwip/igmp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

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

#include "host_lwip.h"

using namespace host_lwip;

// An app gets it from mros2.cpp, which this test does not link.
namespace rtps {
namespace Config {
std::array<uint8_t, 4> IP_ADDRESS{{127, 0, 0, 1}};
}
}  // namespace rtps


namespace {

// ---- RTPS submessages in the captured datagrams ----------------------------

constexpr uint8_t SUBMESSAGE_HEARTBEAT = 0x07;
constexpr uint8_t SUBMESSAGE_DATA = 0x15;

struct Event {
  uint8_t kind;  // SUBMESSAGE_DATA or SUBMESSAGE_HEARTBEAT
};

bool sameEntity(const uint8_t *bytes, const rtps::EntityId_t &id) {
  return bytes[0] == id.entityKey[0] && bytes[1] == id.entityKey[1] &&
         bytes[2] == id.entityKey[2] &&
         bytes[3] == static_cast<uint8_t>(id.entityKind);
}

// DATA and HEARTBEAT submessages of one writer, in the order they were sent.
// The periodic HEARTBEATs of the writer's own heartbeat task are left out:
// they are sent independently of any DATA.
// With a destination, only the datagrams sent to that address count.
std::vector<Event> eventsOfWriter(const rtps::EntityId_t &writerId,
                                  uint32_t destination = 0) {
  std::vector<Event> events;
  for (const auto &datagram : capturedCopy()) {
    if (datagram.task.rfind("HBThread", 0) == 0) {
      continue;
    }
    if (destination != 0 && datagram.destination != destination) {
      continue;
    }
    const auto &bytes = datagram.bytes;
    size_t offset = 20;  // RTPS header
    while (offset + 4 <= bytes.size()) {
      const uint8_t id = bytes[offset];
      const bool littleEndian = (bytes[offset + 1] & 0x01) != 0;
      const uint16_t length =
          littleEndian ? static_cast<uint16_t>(bytes[offset + 2] |
                                               (bytes[offset + 3] << 8))
                       : static_cast<uint16_t>((bytes[offset + 2] << 8) |
                                               bytes[offset + 3]);
      const size_t body = offset + 4;
      if (body + length > bytes.size()) {
        break;
      }
      // DATA: extraFlags(2) octetsToInlineQos(2) readerId(4) writerId(4).
      // HEARTBEAT: readerId(4) writerId(4).
      if (id == SUBMESSAGE_DATA && length >= 12 &&
          sameEntity(&bytes[body + 8], writerId)) {
        events.push_back({SUBMESSAGE_DATA});
      } else if (id == SUBMESSAGE_HEARTBEAT && length >= 8 &&
                 sameEntity(&bytes[body + 4], writerId)) {
        events.push_back({SUBMESSAGE_HEARTBEAT});
      }
      if (length == 0) {
        break;  // the last submessage extends to the end of the datagram
      }
      offset = body + length;
    }
  }
  return events;
}

// Every DATA is followed by a HEARTBEAT before the next DATA.
bool everyDataHasItsHeartbeat(const std::vector<Event> &events,
                              int &dataCount) {
  dataCount = 0;
  bool paired = true;
  bool waitingForHeartbeat = false;
  for (const auto &event : events) {
    if (event.kind == SUBMESSAGE_DATA) {
      paired = paired && !waitingForHeartbeat;
      waitingForHeartbeat = true;
      ++dataCount;
    } else {
      waitingForHeartbeat = false;
    }
  }
  return paired && !waitingForHeartbeat;
}

// hostNumber: last byte of the Reader's IP address and of its GUID prefix.
rtps::ReaderProxy remoteParticipantMessageReader(uint8_t hostNumber = 2) {
  rtps::GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(0x40 + i);
  }
  prefix.id.back() = hostNumber;
  rtps::LocatorIPv4 locator;
  locator.kind = rtps::LocatorKind_t::LOCATOR_KIND_UDPv4;
  locator.address = {127, 0, 0, hostNumber};
  locator.port = 7411;
  return rtps::ReaderProxy(
      rtps::Guid_t{prefix, rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_READER},
      locator, rtps::ReliabilityKind_t::RELIABLE,
      rtps::DurabilityKind_t::TRANSIENT_LOCAL);
}

// ---- tests -----------------------------------------------------------------

void testAssertionWithFullQueueSendsItsHeartbeat() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  if (participant == nullptr) {
    delete domain;
    return;
  }
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteParticipantMessageReader());

  // The worker threads are not started, so the outgoing queue fills up and
  // newChange() sends the assertion itself.
  int queued = 0;
  while (domain->m_threadPool.addWorkload(writer)) {
    ++queued;
  }
  check(queued > 0, "setup: outgoing queue filled");
  clearCaptured();

  bool asserted = true;
  for (int i = 0; i < 3; ++i) {
    asserted = participant->assertLiveliness(
                   rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC) &&
               asserted;
  }
  check(asserted, "queue full: assertions accepted");
  int dataCount = 0;
  const bool paired = everyDataHasItsHeartbeat(
      eventsOfWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER),
      dataCount);
  check(dataCount == 3,
        "queue full: each assertion is sent by the calling task");
  check(paired, "queue full: each assertion is followed by its HEARTBEAT");

  domain->m_threadPool.clearQueues();
  delete domain;
}

void testAssertionsThroughWorkersSendTheirHeartbeats() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr && domain->completeInit(),
        "setup: domain started");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteParticipantMessageReader());
  sleepMs(50);
  clearCaptured();

  for (int i = 0; i < 50; ++i) {
    participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC);
    if (i % 5 == 0) {
      sleepMs(1);
    }
  }
  sleepMs(200);
  domain->stop();

  int dataCount = 0;
  const bool paired = everyDataHasItsHeartbeat(
      eventsOfWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER),
      dataCount);
  check(dataCount > 0, "workers: assertions were sent");
  check(paired, "workers: every assertion sent is followed by a HEARTBEAT");
  delete domain;
}

void testHeartbeatFollowsTheRequestedChange() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->setHistoryDepth(4);
  writer->addNewMatchedReader(remoteParticipantMessageReader());
  clearCaptured();

  // Workers not started and the queue has room: both changes stay queued
  // until progress() runs; each call sends the next change.
  const uint8_t payload[24] = {};
  const bool added =
      writer->newChange(rtps::ChangeKind_t::ALIVE, payload, sizeof(payload)) !=
          nullptr &&
      writer->newChangeWithHeartbeat(rtps::ChangeKind_t::ALIVE, payload,
                                     sizeof(payload)) != nullptr;
  check(added &&
            eventsOfWriter(
                rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER)
                .empty(),
        "setup: two changes queued");
  for (int i = 0; i < 3; ++i) {
    writer->progress();
  }

  const auto events =
      eventsOfWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  const bool order = events.size() == 3 && events[0].kind == SUBMESSAGE_DATA &&
                     events[1].kind == SUBMESSAGE_DATA &&
                     events[2].kind == SUBMESSAGE_HEARTBEAT;
  check(order,
        "the HEARTBEAT follows the DATA it was requested for, not an earlier one");

  domain->m_threadPool.clearQueues();
  delete domain;
}

void testAssertionReplacedWhileSentKeepsItsHeartbeat() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteParticipantMessageReader());
  clearCaptured();

  // The first assertion waits in the queue. While its DATA is on the way, a
  // second assertion replaces it in the Keep Last 1 history.
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: first assertion queued");
  {
    std::lock_guard<std::mutex> guard(sendHookMutex);
    hookMutexTarget =
        &static_cast<rtps::StatefulWriter *>(writer)->m_mutex;
    hookDatagramSent = false;
    sendHook = [participant] {
      participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC);
    };
  }
  for (int i = 0; i < 3; ++i) {
    writer->progress();
  }

  const auto events =
      eventsOfWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  const bool order = events.size() == 4 && events[0].kind == SUBMESSAGE_DATA &&
                     events[1].kind == SUBMESSAGE_HEARTBEAT &&
                     events[2].kind == SUBMESSAGE_DATA &&
                     events[3].kind == SUBMESSAGE_HEARTBEAT;
  check(order,
        "an assertion replaced while being sent still gets its HEARTBEAT");
  {
    std::lock_guard<std::mutex> guard(sendHookMutex);
    check(!sendHook, "setup: the second assertion was made after the first DATA");
    sendHook = nullptr;
    hookMutexTarget = nullptr;
  }

  domain->m_threadPool.clearQueues();
  delete domain;
}

uint32_t addressOfHost(uint8_t hostNumber) {
  return rtps::transformIP4ToU32(127, 0, 0, hostNumber).addr;
}

// DATA and HEARTBEAT of the participant message writer sent to one address, in
// order, as a string such as "DH".
std::string sentToAddress(uint32_t address) {
  std::string sent;
  for (const auto &event : eventsOfWriter(
           rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER, address)) {
    sent += event.kind == SUBMESSAGE_DATA ? 'D' : 'H';
  }
  return sent;
}

std::string sentToHost(uint8_t hostNumber) {
  return sentToAddress(addressOfHost(hostNumber));
}

// Readers that name this multicast group share one multicast DATA: only the
// first of them sends it, the others get no datagram of their own.
uint32_t multicastGroupAddress(uint8_t groupNumber = 1) {
  return rtps::transformIP4ToU32(239, 255, 0, groupNumber).addr;
}

rtps::ReaderProxy remoteReaderInMulticastGroup(uint8_t hostNumber,
                                               uint8_t groupNumber = 1) {
  rtps::ReaderProxy reader = remoteParticipantMessageReader(hostNumber);
  reader.remoteMulticastLocator.kind = rtps::LocatorKind_t::LOCATOR_KIND_UDPv4;
  reader.remoteMulticastLocator.address = {239, 255, 0, groupNumber};
  reader.remoteMulticastLocator.port = 7401;
  return reader;
}

// Two matched Readers; sending to one of them fails. Both positions in the
// matched Reader list are covered, since the writer sends in that order.
void testFailedSendToOneReaderKeepsTheOtherHeartbeat(uint8_t failingHost,
                                                     uint8_t workingHost,
                                                     const char *position) {
  const std::string prefix = std::string("send fails for the ") + position +
                             " of two readers: ";
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteParticipantMessageReader(2));
  writer->addNewMatchedReader(remoteParticipantMessageReader(3));
  check(writer->getNumMatchedReader() == 2, "setup: two readers matched");
  clearCaptured();
  setFailingDestinations({addressOfHost(failingHost)});

  // Workers not started: the assertion waits until progress() runs here.
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: assertion queued");
  writer->progress();
  check(sentToHost(workingHost) == "DH",
        (prefix + "the other one gets a HEARTBEAT right after its DATA")
            .c_str());
  check(sentToHost(failingHost).empty(),
        (prefix + "nothing reached the failing one").c_str());
  check(writer->getControlSendFailureCount() == 0,
        (prefix + "no HEARTBEAT is tried for a DATA that was not sent")
            .c_str());

  // The retry reaches both Readers, and each DATA has its HEARTBEAT again.
  setFailingDestinations({});
  clearCaptured();
  writer->progress();
  check(sentToHost(failingHost) == "DH" && sentToHost(workingHost) == "DH",
        (prefix + "the retry sends DATA and HEARTBEAT to both").c_str());
  clearCaptured();
  writer->progress();
  check(sentToHost(failingHost).empty() && sentToHost(workingHost).empty(),
        (prefix + "nothing is left to send after the retry").c_str());

  domain->m_threadPool.clearQueues();
  delete domain;
}

// Hosts 2 and 3 share a multicast group, host 4 is reached by unicast. The
// group's one DATA is sent for host 2 and covers host 3. When that multicast
// send fails, neither of the two gets a HEARTBEAT: it would announce a sample
// they do not have. Host 4 got its DATA and gets its HEARTBEAT at once.
void testFailedMulticastSendGivesNoHeartbeatToTheGroup() {
  const char *prefix = "multicast group, send fails: ";
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(2));
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(3));
  writer->addNewMatchedReader(remoteParticipantMessageReader(4));
  check(writer->getNumMatchedReader() == 3, "setup: three readers matched");

  // Control: with the multicast send working, one DATA reaches the group and
  // all three Readers get their HEARTBEAT.
  clearCaptured();
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: first assertion queued");
  writer->progress();
  check(sentToAddress(multicastGroupAddress()) == "D",
        "multicast group, send works: one DATA reaches the group");
  check(sentToHost(2) == "H" && sentToHost(3) == "H" && sentToHost(4) == "DH",
        "multicast group, send works: every Reader gets a HEARTBEAT");

  clearCaptured();
  setFailingDestinations({multicastGroupAddress()});
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: second assertion queued");
  writer->progress();
  check(sentToAddress(multicastGroupAddress()).empty(),
        (std::string(prefix) + "nothing reached the group").c_str());
  check(sentToHost(2).empty() && sentToHost(3).empty(),
        (std::string(prefix) + "no HEARTBEAT for a Reader of the group")
            .c_str());
  check(sentToHost(4) == "DH",
        (std::string(prefix) + "the unicast Reader gets DATA and HEARTBEAT")
            .c_str());

  // The retry reaches the group, and its Readers get their HEARTBEAT.
  setFailingDestinations({});
  clearCaptured();
  writer->progress();
  check(sentToAddress(multicastGroupAddress()) == "D" &&
            sentToHost(2) == "H" && sentToHost(3) == "H",
        (std::string(prefix) + "the retry sends the DATA and the HEARTBEATs")
            .c_str());

  domain->m_threadPool.clearQueues();
  delete domain;
}

// Hosts 2 and 3 share one multicast group, hosts 5 and 6 another. Only the
// send for the first group fails: its result must not be taken from the other.
void testFailedMulticastSendLeavesTheOtherGroupAlone() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(2, 1));
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(3, 1));
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(5, 2));
  writer->addNewMatchedReader(remoteReaderInMulticastGroup(6, 2));
  check(writer->getNumMatchedReader() == 4, "setup: four readers matched");
  clearCaptured();
  setFailingDestinations({multicastGroupAddress(1)});
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: assertion queued");
  writer->progress();
  check(sentToHost(2).empty() && sentToHost(3).empty(),
        "two multicast groups: no HEARTBEAT for the group whose send failed");
  check(sentToAddress(multicastGroupAddress(2)) == "D" &&
            sentToHost(5) == "H" && sentToHost(6) == "H",
        "two multicast groups: the other one gets DATA and HEARTBEATs");
  setFailingDestinations({});

  domain->m_threadPool.clearQueues();
  delete domain;
}

// Two unicast Readers, and sending to one fails. A second assertion replaces
// the first one while it is being sent, so the first one is never retried.
void testFailedSendOfReplacedAssertionKeepsTheOtherHeartbeat() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  check(participant != nullptr, "setup: participant created");
  rtps::Writer *writer = participant->m_participantMessageWriter;
  writer->addNewMatchedReader(remoteParticipantMessageReader(2));
  writer->addNewMatchedReader(remoteParticipantMessageReader(3));
  clearCaptured();
  setFailingDestinations({addressOfHost(2)});
  check(participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC),
        "setup: first assertion queued");
  {
    std::lock_guard<std::mutex> guard(sendHookMutex);
    hookMutexTarget = &static_cast<rtps::StatefulWriter *>(writer)->m_mutex;
    hookDatagramSent = false;
    sendHook = [participant] {
      participant->assertLiveliness(rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC);
    };
  }
  writer->progress();
  {
    std::lock_guard<std::mutex> guard(sendHookMutex);
    check(!sendHook, "setup: the second assertion was made after the first DATA");
    sendHook = nullptr;
    hookMutexTarget = nullptr;
  }
  setFailingDestinations({});
  writer->progress();
  check(sentToHost(3) == "DHDH",
        "replaced after a partial send: both DATA have their HEARTBEAT");
  check(sentToHost(2) == "DH",
        "replaced after a partial send: the failing reader gets the new one");

  domain->m_threadPool.clearQueues();
  delete domain;
}

void testStopWaitsForBusySpdpTask() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  check(domain->createParticipant() != nullptr && domain->completeInit(),
        "setup: domain started");
  // Catch the SPDP task inside its next lock (after one resend period).
  spdpInsideLock = 0;
  slowSpdpLock = true;
  const auto deadline = Clock::now() + std::chrono::milliseconds(
                                           rtps::Config::SPDP_RESEND_PERIOD_MS + 500);
  while (spdpInsideLock.load() == 0 && Clock::now() < deadline) {
    sleepMs(1);
  }
  check(spdpInsideLock.load() == 1, "setup: SPDP task is busy");
  domain->stop();
  check(spdpInsideLock.load() == 0 && liveCount("SPDPThread") <= 1,
        "busy SPDP: stop() returns only after the task left its work");
  check(waitForNoTasks(100), "busy SPDP: every task has exited");
  watchForLateAccesses(rtps::Config::SPDP_RESEND_PERIOD_MS + 300);
  check(lateAccesses == 0, "busy SPDP: no task touches the domain afterwards");
  slowSpdpLock = false;
  delete domain;
}

void testMonitorFailureRollsBackStartedTasks() {
  resetTasks({"QoSMonitor"});
  auto *domain = new rtps::Domain();
  check(domain->createParticipant() != nullptr, "setup: participant created");

  const bool started = domain->completeInit();
  check(!started, "monitor failure: completeInit() fails");
  check(createdCount("SPDPThread") == 1 && createdCount("WriterThread") > 0,
        "monitor failure: SPDP and the workers had started first");
  check(!domain->m_initComplete,
        "monitor failure: the domain is not marked initialized");
  check(waitForNoTasks(100), "monitor failure: no task is left running");
  // The SPDP task would wake up after one resend period.
  watchForLateAccesses(rtps::Config::SPDP_RESEND_PERIOD_MS + 300);
  check(lateAccesses == 0,
        "monitor failure: no task touches the domain afterwards");

  resetTasks({});
  check(domain->completeInit() && domain->m_initComplete,
        "retry: completeInit() succeeds once the monitor can start");
  check(liveCount("SPDPThread") == 1 && liveCount("QoSMonitor") == 1,
        "retry: SPDP and the monitor run");

  const auto stopBegin = Clock::now();
  domain->stop();
  const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                          Clock::now() - stopBegin)
                          .count();
  check(stopMs < rtps::Config::SPDP_RESEND_PERIOD_MS / 2,
        "stop: returns without waiting for the SPDP resend period");
  check(waitForNoTasks(100), "stop: every task has exited");
  watchForLateAccesses(rtps::Config::SPDP_RESEND_PERIOD_MS + 300);
  check(lateAccesses == 0, "stop: no task touches the domain afterwards");

  check(!domain->m_initComplete && domain->completeInit() &&
            liveCount("SPDPThread") == 1 && liveCount("QoSMonitor") == 1,
        "restart: completeInit() after stop() starts the tasks again");
  domain->stop();
  check(waitForNoTasks(100), "restart: the second stop() ends every task");
  delete domain;
  check(waitForNoTasks(100, false),
        "delete: the endpoint HEARTBEAT tasks have exited too");
}

void testSpdpFailureRollsBackWorkers() {
  resetTasks({"SPDPThread"});
  auto *domain = new rtps::Domain();
  check(domain->createParticipant() != nullptr, "setup: participant created");
  check(!domain->completeInit() && !domain->m_initComplete,
        "SPDP failure: completeInit() fails, domain not initialized");
  check(createdCount("QoSMonitor") == 0,
        "SPDP failure: the monitor is not started");
  check(waitForNoTasks(100), "SPDP failure: the workers are stopped");
  delete domain;
}

void testWorkerFailureStartsNothingElse() {
  resetTasks({"ReaderThread"});
  auto *domain = new rtps::Domain();
  check(domain->createParticipant() != nullptr, "setup: participant created");
  check(!domain->completeInit() && !domain->m_initComplete,
        "worker failure: completeInit() fails, domain not initialized");
  check(createdCount("SPDPThread") == 0 && createdCount("QoSMonitor") == 0,
        "worker failure: SPDP and the monitor are not started");
  check(waitForNoTasks(100), "worker failure: started workers are stopped");
  delete domain;
}

}  // namespace

// ---- Reader payload check ---------------------------------------------------

int deliveredInt32 = 0;
int32_t lastInt32 = 0;
int payloadCheckCallee = 0;

void deliverInt32(void *, const rtps::ReaderCacheChange &change) {
  ++deliveredInt32;
  std_msgs::msg::Int32 message;
  if (mros2::copyMessageFromBoundedBuffer(message, change.getData() + 4,
                                          change.getDataSize() - 4U)) {
    lastInt32 = message.data;
  }
}

// What Subscriber::payload_validator<std_msgs::msg::Int32> does.
bool checkInt32Payload(void *callee, const rtps::ReaderCacheChange &change) {
  return callee != nullptr &&
         mros2::validateSerializedPayload<std_msgs::msg::Int32>(
             change.getData(), change.getDataSize());
}

// A bundled std_msgs/Int32 subscription: a sample shorter than its 4-byte
// value is dropped by the Reader before the application callback runs.
void testIncompletePrimitiveRejectedBeforeCallback() {
  resetTasks({});
  auto *domain = new rtps::Domain();
  rtps::Participant *participant = domain->createParticipant();
  rtps::Reader *reader =
      participant == nullptr
          ? nullptr
          : domain->createReader(
                *participant, "rt/int32", "std_msgs::msg::dds_::Int32_", false,
                rtps::ReliabilityKind_t::BEST_EFFORT,
                rtps::DurabilityKind_t::VOLATILE, {0}, 0, 0, 0, 0, 0,
                deliverInt32, nullptr, checkInt32Payload, &payloadCheckCallee);
  check(reader != nullptr, "setup: Best Effort Int32 reader created");
  if (reader == nullptr) {
    delete domain;
    return;
  }
  rtps::GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(0x50 + i);
  }
  rtps::Guid_t writerGuid{
      prefix, rtps::EntityId_t{{0, 0, 1},
                               rtps::EntityKind_t::USER_DEFINED_WRITER_WITHOUT_KEY}};
  rtps::LocatorIPv4 locator;
  locator.kind = rtps::LocatorKind_t::LOCATOR_KIND_UDPv4;
  locator.address = {127, 0, 0, 3};
  locator.port = 7411;
  check(reader->addNewMatchedWriter(rtps::WriterProxy(writerGuid, locator)),
        "setup: remote writer matched");

  const uint8_t encapsulationOnly[4] = {0, 1, 0, 0};
  const uint8_t twoBytes[6] = {0, 1, 0, 0, 0x2a, 0};
  const uint8_t complete[8] = {0, 1, 0, 0, 0x2a, 0, 0, 0};
  const uint32_t dropsBefore = reader->getUnsupportedPayloadDropCount();
  rtps::ReaderCacheChange headerOnly(rtps::ChangeKind_t::ALIVE, writerGuid,
                                     {0, 1}, encapsulationOnly,
                                     sizeof(encapsulationOnly));
  reader->newChange(headerOnly);
  rtps::ReaderCacheChange shortValue(rtps::ChangeKind_t::ALIVE, writerGuid,
                                     {0, 2}, twoBytes, sizeof(twoBytes));
  reader->newChange(shortValue);
  check(deliveredInt32 == 0 &&
            reader->getUnsupportedPayloadDropCount() == dropsBefore + 2,
        "Int32: 0- and 2-byte values dropped before the callback");

  rtps::ReaderCacheChange full(rtps::ChangeKind_t::ALIVE, writerGuid, {0, 3},
                               complete, sizeof(complete));
  reader->newChange(full);
  check(deliveredInt32 == 1 && lastInt32 == 42,
        "Int32: a complete sample reaches the callback");

  delete domain;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  testNetif.ip_addr = rtps::transformIP4ToU32(127, 0, 0, 1);
  testNetif.netmask = rtps::transformIP4ToU32(255, 0, 0, 0);

  testAssertionWithFullQueueSendsItsHeartbeat();
  testAssertionsThroughWorkersSendTheirHeartbeats();
  testHeartbeatFollowsTheRequestedChange();
  testAssertionReplacedWhileSentKeepsItsHeartbeat();
  testFailedSendToOneReaderKeepsTheOtherHeartbeat(2, 3, "first");
  testFailedSendToOneReaderKeepsTheOtherHeartbeat(3, 2, "second");
  testFailedSendOfReplacedAssertionKeepsTheOtherHeartbeat();
  testFailedMulticastSendGivesNoHeartbeatToTheGroup();
  testFailedMulticastSendLeavesTheOtherGroupAlone();
  testStopWaitsForBusySpdpTask();
  testMonitorFailureRollsBackStartedTasks();
  testSpdpFailureRollsBackWorkers();
  testWorkerFailureStartsNothingElse();
  testIncompletePrimitiveRejectedBeforeCallback();

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
