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

using Clock = std::chrono::steady_clock;
const Clock::time_point startTime = Clock::now();

void sleepMs(uint32_t ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// ---- tasks -----------------------------------------------------------------

std::mutex taskMutex;
std::map<std::string, int> liveTasks;
std::map<std::string, int> createdTasks;
std::set<std::string> failingTasks;
thread_local const char *currentTask = nullptr;

// While set, any lwIP call from a task counts as a late access: the tasks
// were expected to have stopped.
std::atomic<bool> tasksMustBeStopped{false};
std::atomic<int> lateAccesses{0};

void noteAccess() {
  if (currentTask != nullptr && tasksMustBeStopped.load()) {
    ++lateAccesses;
  }
}

// When set, the SPDP task stays 300 ms in its next mutex lock, as if
// preempted in the middle of an announcement.
std::atomic<bool> slowSpdpLock{false};
std::atomic<int> spdpInsideLock{0};

int liveCount(const std::string &name) {
  std::lock_guard<std::mutex> guard(taskMutex);
  auto it = liveTasks.find(name);
  return it == liveTasks.end() ? 0 : it->second;
}

int createdCount(const std::string &name) {
  std::lock_guard<std::mutex> guard(taskMutex);
  auto it = createdTasks.find(name);
  return it == createdTasks.end() ? 0 : it->second;
}

// The tasks completeInit() starts. Each reliable writer also has a HEARTBEAT
// task, which belongs to the endpoint and ends when the endpoint is destroyed.
const std::set<std::string> domainTasks = {"WriterThread", "ReaderThread",
                                           "SPDPThread", "QoSMonitor"};

int liveTotal(bool domainTasksOnly) {
  std::lock_guard<std::mutex> guard(taskMutex);
  int sum = 0;
  for (const auto &entry : liveTasks) {
    if (!domainTasksOnly || domainTasks.count(entry.first) != 0) {
      sum += entry.second;
    }
  }
  return sum;
}

// A task clears its active flag as its last access to the Domain and only
// then returns; allow it that last step.
bool waitForNoTasks(uint32_t timeoutMs, bool domainTasksOnly = true) {
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
  while (liveTotal(domainTasksOnly) != 0) {
    if (Clock::now() > deadline) {
      std::lock_guard<std::mutex> guard(taskMutex);
      for (const auto &entry : liveTasks) {
        if (entry.second != 0) {
          std::printf("    still running: %s x%d\n", entry.first.c_str(),
                      entry.second);
        }
      }
      return false;
    }
    sleepMs(1);
  }
  return true;
}

void resetTasks(std::set<std::string> failing) {
  std::lock_guard<std::mutex> guard(taskMutex);
  createdTasks.clear();
  failingTasks = std::move(failing);
}

void watchForLateAccesses(uint32_t ms) {
  lateAccesses = 0;
  tasksMustBeStopped = true;
  sleepMs(ms);
  tasksMustBeStopped = false;
}

// ---- lwIP objects ----------------------------------------------------------

struct Semaphore {
  std::mutex mutex;
  std::condition_variable cv;
  uint32_t count = 0;
};

struct CapturedDatagram {
  std::vector<uint8_t> bytes;
  std::string task;  // empty for the test's own thread
};

std::mutex captureMutex;
std::vector<CapturedDatagram> captured;
std::recursive_mutex tcpipCore;
struct netif testNetif {};

// Runs once, after the next datagram has been sent, just before the sending
// task locks hookMutexTarget again: the window between a writer sending a
// DATA and progress() locking the writer again.
std::mutex sendHookMutex;
std::function<void()> sendHook;
sys_mutex_t *hookMutexTarget = nullptr;
bool hookDatagramSent = false;

std::function<void()> takeSendHook(sys_mutex_t *mutex) {
  std::lock_guard<std::mutex> guard(sendHookMutex);
  if (!sendHook || !hookDatagramSent || mutex != hookMutexTarget) {
    return nullptr;
  }
  auto hook = std::move(sendHook);
  sendHook = nullptr;
  return hook;
}

void noteDatagramSent() {
  std::lock_guard<std::mutex> guard(sendHookMutex);
  hookDatagramSent = static_cast<bool>(sendHook);
}

void clearCaptured() {
  std::lock_guard<std::mutex> guard(captureMutex);
  captured.clear();
}

std::vector<CapturedDatagram> capturedCopy() {
  std::lock_guard<std::mutex> guard(captureMutex);
  return captured;
}

}  // namespace

extern "C" {
struct netif *netif_default = &testNetif;
const ip_addr_t ip_addr_any = {};

err_t sys_mutex_new(sys_mutex_t *mutex) {
  *mutex = reinterpret_cast<sys_mutex_t>(new std::mutex());
  return ERR_OK;
}
void sys_mutex_free(sys_mutex_t *mutex) {
  delete reinterpret_cast<std::mutex *>(*mutex);
  *mutex = nullptr;
}
void sys_mutex_lock(sys_mutex_t *mutex) {
  noteAccess();
  if (auto hook = takeSendHook(mutex)) {
    hook();
  }
  if (currentTask != nullptr && std::strcmp(currentTask, "SPDPThread") == 0 &&
      slowSpdpLock.exchange(false)) {
    ++spdpInsideLock;
    sleepMs(300);
    reinterpret_cast<std::mutex *>(*mutex)->lock();
    --spdpInsideLock;
    return;
  }
  reinterpret_cast<std::mutex *>(*mutex)->lock();
}
void sys_mutex_unlock(sys_mutex_t *mutex) {
  reinterpret_cast<std::mutex *>(*mutex)->unlock();
}

err_t sys_sem_new(sys_sem_t *sem, u8_t count) {
  auto *semaphore = new Semaphore();
  semaphore->count = count;
  *sem = reinterpret_cast<sys_sem_t>(semaphore);
  return ERR_OK;
}
void sys_sem_free(sys_sem_t *sem) {
  delete reinterpret_cast<Semaphore *>(*sem);
  *sem = nullptr;
}
int sys_sem_valid(sys_sem_t *sem) { return *sem != nullptr; }
void sys_sem_signal(sys_sem_t *sem) {
  auto *semaphore = reinterpret_cast<Semaphore *>(*sem);
  std::lock_guard<std::mutex> guard(semaphore->mutex);
  ++semaphore->count;
  semaphore->cv.notify_one();
}
u32_t sys_arch_sem_wait(sys_sem_t *sem, u32_t timeout) {
  noteAccess();
  auto *semaphore = reinterpret_cast<Semaphore *>(*sem);
  std::unique_lock<std::mutex> lock(semaphore->mutex);
  const auto begin = Clock::now();
  auto ready = [semaphore] { return semaphore->count > 0; };
  if (timeout == 0) {
    semaphore->cv.wait(lock, ready);
  } else if (!semaphore->cv.wait_for(lock, std::chrono::milliseconds(timeout),
                                     ready)) {
    return SYS_ARCH_TIMEOUT;
  }
  --semaphore->count;
  return static_cast<u32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                Clock::now() - begin)
                                .count());
}

sys_thread_t sys_thread_new(const char *name, lwip_thread_fn function,
                            void *arg, int, int) {
  const std::string taskName = name;
  {
    std::lock_guard<std::mutex> guard(taskMutex);
    if (failingTasks.count(taskName) != 0) {
      return sys_thread_t{};
    }
    ++createdTasks[taskName];
    ++liveTasks[taskName];
  }
  std::thread([taskName, function, arg] {
    currentTask = taskName.c_str();
    function(arg);
    std::lock_guard<std::mutex> guard(taskMutex);
    --liveTasks[taskName];
  }).detach();
  static int handle;
  return reinterpret_cast<sys_thread_t>(&handle);
}

void sys_msleep(u32_t ms) {
  noteAccess();
  sleepMs(ms);
}
u32_t sys_now(void) {
  return static_cast<u32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                Clock::now() - startTime)
                                .count());
}
void sys_lock_tcpip_core(void) { tcpipCore.lock(); }
void sys_unlock_tcpip_core(void) { tcpipCore.unlock(); }

uint32_t osKernelGetTickCount(void) { return sys_now(); }
osStatus_t osDelay(uint32_t ticks) {
  sleepMs(ticks);
  return osOK;
}
char *ip4addr_ntoa(const ip4_addr_t *) {
  static char text[] = "0.0.0.0";
  return text;
}
err_t igmp_joingroup(const ip4_addr_t *, const ip4_addr_t *) { return ERR_OK; }

struct udp_pcb *udp_new(void) {
  return static_cast<struct udp_pcb *>(std::calloc(1, sizeof(struct udp_pcb)));
}
void udp_remove(struct udp_pcb *pcb) { std::free(pcb); }
err_t udp_bind(struct udp_pcb *, const ip_addr_t *, u16_t) { return ERR_OK; }
void udp_recv(struct udp_pcb *, udp_recv_fn, void *) {}
err_t udp_sendto(struct udp_pcb *, struct pbuf *p, const ip_addr_t *, u16_t) {
  noteAccess();
  noteDatagramSent();
  CapturedDatagram datagram;
  datagram.task = currentTask != nullptr ? currentTask : "";
  for (struct pbuf *q = p; q != nullptr; q = q->next) {
    const auto *bytes = static_cast<const uint8_t *>(q->payload);
    datagram.bytes.insert(datagram.bytes.end(), bytes, bytes + q->len);
  }
  std::lock_guard<std::mutex> guard(captureMutex);
  captured.push_back(std::move(datagram));
  return ERR_OK;
}

struct pbuf *pbuf_alloc(pbuf_layer, u16_t length, pbuf_type) {
  noteAccess();
  auto *p = static_cast<struct pbuf *>(std::calloc(1, sizeof(struct pbuf)));
  p->payload = std::calloc(1, length == 0 ? 1 : length);
  p->len = length;
  p->tot_len = length;
  p->ref = 1;
  return p;
}
void pbuf_ref(struct pbuf *p) { ++p->ref; }
u8_t pbuf_free(struct pbuf *p) {
  u8_t freed = 0;
  while (p != nullptr && --p->ref == 0) {
    struct pbuf *next = p->next;
    std::free(p->payload);
    std::free(p);
    ++freed;
    p = next;
  }
  return freed;
}
void pbuf_cat(struct pbuf *head, struct pbuf *tail) {
  struct pbuf *p = head;
  for (; p->next != nullptr; p = p->next) {
    p->tot_len = static_cast<u16_t>(p->tot_len + tail->tot_len);
  }
  p->tot_len = static_cast<u16_t>(p->tot_len + tail->tot_len);
  p->next = tail;
}
err_t pbuf_take_at(struct pbuf *buf, const void *data, u16_t len,
                   u16_t offset) {
  const auto *source = static_cast<const uint8_t *>(data);
  for (struct pbuf *q = buf; q != nullptr && len > 0; q = q->next) {
    if (offset >= q->len) {
      offset = static_cast<u16_t>(offset - q->len);
      continue;
    }
    const u16_t chunk = std::min<u16_t>(static_cast<u16_t>(q->len - offset), len);
    std::memcpy(static_cast<uint8_t *>(q->payload) + offset, source, chunk);
    source += chunk;
    len = static_cast<u16_t>(len - chunk);
    offset = 0;
  }
  return len == 0 ? ERR_OK : ERR_MEM;
}
err_t pbuf_copy(struct pbuf *to, const struct pbuf *from) {
  std::vector<uint8_t> bytes;
  for (const struct pbuf *q = from; q != nullptr; q = q->next) {
    const auto *data = static_cast<const uint8_t *>(q->payload);
    bytes.insert(bytes.end(), data, data + q->len);
  }
  return pbuf_take_at(to, bytes.data(), static_cast<u16_t>(bytes.size()), 0);
}
}  // extern "C"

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
std::vector<Event> eventsOfWriter(const rtps::EntityId_t &writerId) {
  std::vector<Event> events;
  for (const auto &datagram : capturedCopy()) {
    if (datagram.task.rfind("HBThread", 0) == 0) {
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

rtps::ReaderProxy remoteParticipantMessageReader() {
  rtps::GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(0x40 + i);
  }
  rtps::LocatorIPv4 locator;
  locator.kind = rtps::LocatorKind_t::LOCATOR_KIND_UDPv4;
  locator.address = {127, 0, 0, 2};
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
  testStopWaitsForBusySpdpTask();
  testMonitorFailureRollsBackStartedTasks();
  testSpdpFailureRollsBackWorkers();
  testWorkerFailureStartsNothingElse();
  testIncompletePrimitiveRejectedBeforeCallback();

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
