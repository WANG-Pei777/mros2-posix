/* Host-side tests for two discovery paths in embeddedRTPS, built from the real
 * Participant, SEDPAgent and SPDPAgent sources:
 *
 *  - Expiry of a remote participant: the participant, its cached SEDP
 *    endpoints, its proxies in local endpoints and its writer-to-reader
 *    mappings are removed in one SEDP critical section, and a lease refreshed
 *    after the expiry scan keeps the participant.
 *  - Endpoint creation: a writer or reader whose SEDP announcement is not
 *    accepted is neither registered nor matched.
 *
 * lwIP's mutex functions are replaced by tracked mutexes that check the lock
 * order SPDP -> SEDP -> Participant::m_mutex -> m_mappingMutex. */

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// The tests reach into the agents' mutexes and caches.
#define private public
#define protected public
#include "rtps/entities/Participant.h"
#include "rtps/entities/Reader.h"
#include "rtps/entities/Writer.h"
#include "rtps/discovery/ParticipantProxyData.h"
#include "rtps/communication/UdpDriver.h"
#undef private
#undef protected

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

// ---- tracked mutexes -------------------------------------------------------

enum Rank : int { UNRANKED = -1, SPDP = 0, SEDP = 1, PARTICIPANT = 2, MAPPING = 3 };

struct TrackedMutex {
  std::mutex mutex;
  int rank = UNRANKED;
  int nestedLocks = 0;  // recursive locks by the owner, not really taken
};

thread_local std::vector<TrackedMutex *> heldMutexes;
std::atomic<int> lockOrderViolations{0};
std::atomic<int> recursiveLocks{0};
// Runs once, before the next lock of a mutex with this rank is taken.
std::mutex hookMutex;
int hookRank = UNRANKED;
std::function<void()> hook;

void setHook(int rank, std::function<void()> fn) {
  std::lock_guard<std::mutex> guard(hookMutex);
  hookRank = rank;
  hook = std::move(fn);
}

bool hookPending() {
  std::lock_guard<std::mutex> guard(hookMutex);
  return static_cast<bool>(hook);
}

std::function<void()> takeHook(int rank) {
  std::lock_guard<std::mutex> guard(hookMutex);
  if (!hook || rank != hookRank) {
    return nullptr;
  }
  auto fn = std::move(hook);
  hook = nullptr;
  return fn;
}

TrackedMutex *tracked(sys_mutex_t *mutex) {
  return static_cast<TrackedMutex *>(*mutex);
}

bool holds(int rank) {
  for (auto *mutex : heldMutexes) {
    if (mutex->rank == rank) {
      return true;
    }
  }
  return false;
}

std::atomic<uint32_t> fakeTicks{1000};

void letTimePass() {
  // Ages every lease on both clocks ParticipantProxyData may use: the tick
  // count on FreeRTOS-like builds, std::chrono on unix.
  fakeTicks += 10;
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

}  // namespace

extern "C" {
err_t sys_mutex_new(sys_mutex_t *mutex) {
  *mutex = new TrackedMutex();
  return ERR_OK;
}
void sys_mutex_free(sys_mutex_t *mutex) {
  delete tracked(mutex);
  *mutex = nullptr;
}
void sys_mutex_lock(sys_mutex_t *mutex) {
  TrackedMutex *target = tracked(mutex);
  if (auto run = takeHook(target->rank)) {
    run();
  }
  for (auto *held : heldMutexes) {
    if (held == target) {
      ++recursiveLocks;  // would deadlock on a non-recursive lwIP mutex
      ++target->nestedLocks;
      return;
    }
    if (target->rank != UNRANKED && held->rank > target->rank) {
      ++lockOrderViolations;
    }
  }
  target->mutex.lock();
  heldMutexes.push_back(target);
}
void sys_mutex_unlock(sys_mutex_t *mutex) {
  TrackedMutex *target = tracked(mutex);
  if (target->nestedLocks > 0) {
    --target->nestedLocks;
    return;
  }
  for (auto it = heldMutexes.rbegin(); it != heldMutexes.rend(); ++it) {
    if (*it == target) {
      heldMutexes.erase(std::next(it).base());
      target->mutex.unlock();
      return;
    }
  }
}
sys_thread_t sys_thread_new(const char *, lwip_thread_fn, void *, int, int) {
  return nullptr;
}
// No task is started here, so the SPDP wake-up semaphore is never waited on.
err_t sys_sem_new(sys_sem_t *sem, u8_t) {
  static int token;
  *sem = &token;
  return ERR_OK;
}
void sys_sem_free(sys_sem_t *sem) { *sem = nullptr; }
void sys_sem_signal(sys_sem_t *) {}
u32_t sys_arch_sem_wait(sys_sem_t *, u32_t) { return SYS_ARCH_TIMEOUT; }
void sys_msleep(u32_t) {}
uint32_t osKernelGetTickCount(void) { return fakeTicks; }
osStatus_t osDelay(uint32_t) { return osOK; }
char *ip4addr_ntoa(const ip4_addr_t *) {
  static char text[] = "0.0.0.0";
  return text;
}
}

namespace rtps {
namespace Config {
std::array<uint8_t, 4> IP_ADDRESS{{127, 0, 0, 1}};
}
bool UdpDriver::isSameSubnet(ip4_addr_t) { return true; }
bool UdpDriver::isMulticastAddress(ip4_addr_t) { return false; }
}  // namespace rtps

namespace {

using rtps::EntityId_t;
using rtps::EntityKind_t;
using rtps::GuidPrefix_t;
using rtps::Guid_t;

GuidPrefix_t makePrefix(uint8_t seed) {
  GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(seed + i);
  }
  return prefix;
}

Guid_t makeGuid(const GuidPrefix_t &prefix, uint8_t key, EntityKind_t kind) {
  Guid_t guid{};
  guid.prefix = prefix;
  guid.entityId = EntityId_t{{0, 0, key}, kind};
  return guid;
}

void setTopic(rtps::TopicData &topic, const char *name) {
  std::strncpy(topic.topicName, name, sizeof(topic.topicName) - 1);
  std::strncpy(topic.typeName, "std_msgs::msg::dds_::String_",
               sizeof(topic.typeName) - 1);
}

class FakeWriter : public rtps::Writer {
public:
  explicit FakeWriter(const Guid_t &guid) { m_attributes.endpointGuid = guid; }

  int acceptedChanges = 0;
  bool rejectChanges = false;
  int matchedReaders = 0;
  int removedParticipants = 0;
  bool sedpHeldWhileRemoving = true;

  bool addNewMatchedReader(const rtps::ReaderProxy &) override {
    ++matchedReaders;
    return true;
  }
  void removeReader(const Guid_t &) override {}
  void removeReaderOfParticipant(const GuidPrefix_t &) override {
    ++removedParticipants;
    sedpHeldWhileRemoving = sedpHeldWhileRemoving && holds(SEDP);
  }
  void progress() override {}
  const rtps::CacheChange *newChange(rtps::ChangeKind_t, const uint8_t *,
                                     rtps::DataSize_t) override {
    if (rejectChanges) {
      return nullptr;
    }
    ++acceptedChanges;
    // Callers only check the result against nullptr.
    return reinterpret_cast<const rtps::CacheChange *>(&m_changeToken);
  }
  const rtps::CacheChange *
  newChangeCallback(rtps::ChangeKind_t, rtps::CacheChange::SerializerCallback,
                    rtps::FragDataSize_t) override {
    return nullptr;
  }
  void setAllChangesToUnsent() override {}
  void onNewAckNack(const rtps::SubmessageAckNack &,
                    const GuidPrefix_t &) override {}
  bool knowReaderId(const Guid_t &) override { return false; }
  uint32_t getNumMatchedReader() override { return matchedReaders; }
  void setTransmissionHeld(bool) override {}

private:
  alignas(std::max_align_t) unsigned char m_changeToken = 0;
};

class FakeReader : public rtps::Reader {
public:
  explicit FakeReader(const Guid_t &guid) { m_attributes.endpointGuid = guid; }

  int matchedWriters = 0;
  int removedParticipants = 0;
  bool sedpHeldWhileRemoving = true;

  void newChange(const rtps::ReaderCacheChange &) override {}
  void registerCallback(rtps::ddsReaderCallback_fp, void *) override {}
  void registerPayloadValidator(rtps::ddsReaderPayloadValidator_fp,
                                void *) override {}
  bool onNewHeartbeat(const rtps::SubmessageHeartbeat &,
                      const GuidPrefix_t &) override {
    return false;
  }
  bool addNewMatchedWriter(const rtps::WriterProxy &) override {
    ++matchedWriters;
    return true;
  }
  void removeWriter(const Guid_t &) override {}
  void removeWriterOfParticipant(const GuidPrefix_t &) override {
    ++removedParticipants;
    sedpHeldWhileRemoving = sedpHeldWhileRemoving && holds(SEDP);
  }
  bool knowWriterId(const Guid_t &) override { return false; }
  uint32_t getNumMatchedWriters() override { return matchedWriters; }
};

// A participant with fake built-in endpoints and ranked mutexes.
struct LocalParticipant {
  GuidPrefix_t prefix = makePrefix(0x10);
  FakeWriter spdpWriter{makeGuid(prefix, 1, EntityKind_t::BUILD_IN_WRITER_WITH_KEY)};
  FakeReader spdpReader{makeGuid(prefix, 2, EntityKind_t::BUILD_IN_READER_WITH_KEY)};
  FakeWriter sedpPubWriter{makeGuid(prefix, 3, EntityKind_t::BUILD_IN_WRITER_WITH_KEY)};
  FakeReader sedpPubReader{makeGuid(prefix, 4, EntityKind_t::BUILD_IN_READER_WITH_KEY)};
  FakeWriter sedpSubWriter{makeGuid(prefix, 5, EntityKind_t::BUILD_IN_WRITER_WITH_KEY)};
  FakeReader sedpSubReader{makeGuid(prefix, 6, EntityKind_t::BUILD_IN_READER_WITH_KEY)};
  rtps::Participant part{prefix, 0};
  bool ready = false;

  LocalParticipant() {
    rtps::BuiltInEndpoints endpoints{};
    endpoints.spdpWriter = &spdpWriter;
    endpoints.spdpReader = &spdpReader;
    endpoints.sedpPubWriter = &sedpPubWriter;
    endpoints.sedpPubReader = &sedpPubReader;
    endpoints.sedpSubWriter = &sedpSubWriter;
    endpoints.sedpSubReader = &sedpSubReader;
    ready = part.addBuiltInEndpoints(endpoints);
    tracked(&part.m_spdpAgent.m_mutex)->rank = SPDP;
    tracked(&part.m_sedpAgent.m_mutex)->rank = SEDP;
    tracked(&part.m_mutex)->rank = PARTICIPANT;
    tracked(&part.m_mappingMutex)->rank = MAPPING;
  }

  void addRemote(const GuidPrefix_t &remote) {
    rtps::ParticipantProxyData proxy{};
    proxy.m_guid.prefix = remote;
    proxy.m_leaseDuration = rtps::Duration_t{100, 0};
    part.addNewRemoteParticipant(proxy);
  }

  void setLease(const GuidPrefix_t &remote, int32_t seconds) {
    for (auto &proxy : part.m_remoteParticipants) {
      if (proxy.m_guid.prefix == remote) {
        proxy.m_leaseDuration = rtps::Duration_t{seconds, 0};
      }
    }
  }

  // Caches an endpoint of a remote participant as SEDP does for an endpoint
  // that no local endpoint matches.
  void cacheRemoteEndpoints(const GuidPrefix_t &remote, const char *topic) {
    rtps::TopicData writer;
    writer.endpointGuid =
        makeGuid(remote, 0x21, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY);
    setTopic(writer, topic);
    part.m_sedpAgent.addUnmatchedRemoteWriter(writer);
    rtps::TopicData reader;
    reader.endpointGuid =
        makeGuid(remote, 0x22, EntityKind_t::USER_DEFINED_READER_WITH_KEY);
    setTopic(reader, topic);
    part.m_sedpAgent.addUnmatchedRemoteReader(reader);
  }

  // One expiry pass, as SPDPAgent::runBroadcast runs it.
  void runExpiryPass() {
    rtps::Lock lock{part.m_spdpAgent.m_mutex};
    part.checkAndResetHeartbeats();
  }
};

void resetTracking() {
  lockOrderViolations = 0;
  recursiveLocks = 0;
  setHook(UNRANKED, nullptr);
}

// ---- expiry ----------------------------------------------------------------

void testExpiredParticipantIsRemovedCompletely() {
  resetTracking();
  LocalParticipant local;
  check(local.ready, "setup: built-in endpoints are added");
  const GuidPrefix_t expiring = makePrefix(0x40);
  const GuidPrefix_t staying = makePrefix(0x60);
  local.addRemote(expiring);
  local.addRemote(staying);
  local.cacheRemoteEndpoints(expiring, "/expiring");
  local.cacheRemoteEndpoints(staying, "/staying");
  FakeReader userReader{
      makeGuid(local.prefix, 0x31, EntityKind_t::USER_DEFINED_READER_WITH_KEY)};
  const Guid_t expiringWriter =
      makeGuid(expiring, 0x21, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY);
  const Guid_t stayingWriter =
      makeGuid(staying, 0x21, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY);
  local.part.addWriterToReaderMapping(expiringWriter, &userReader);
  local.part.addWriterToReaderMapping(stayingWriter, &userReader);

  local.setLease(expiring, 0);
  letTimePass();
  local.runExpiryPass();

  check(local.part.getRemoteParticipantCount() == 1,
        "expiry: the expired participant is removed, the live one stays");
  check(local.part.findRemoteParticipant(expiring) == nullptr &&
            local.part.findRemoteParticipant(staying) != nullptr,
        "expiry: the removed participant is the expired one");
  check(local.part.m_sedpAgent.getNumRemoteUnmatchedWriters() == 1 &&
            local.part.m_sedpAgent.getNumRemoteUnmatchedReaders() == 1,
        "expiry: the SEDP cache keeps only the live participant's endpoints");
  check(local.part.lookupReaderByWriterGuid(expiringWriter) == nullptr,
        "expiry: the expired participant's writer-to-reader mapping is removed");
  check(local.part.lookupReaderByWriterGuid(stayingWriter) == &userReader,
        "expiry: the live participant's mapping stays");
  check(local.sedpPubWriter.removedParticipants == 1 &&
            local.sedpPubReader.removedParticipants == 1,
        "expiry: local endpoints drop the expired participant's proxies");
  check(local.sedpPubWriter.sedpHeldWhileRemoving &&
            local.sedpPubReader.sedpHeldWhileRemoving,
        "expiry: proxies are removed while the SEDP lock is held");
  check(lockOrderViolations == 0 && recursiveLocks == 0,
        "expiry: expiry keeps the lock order SPDP -> SEDP -> participant -> mapping");
}

void testLiveParticipantIsKept() {
  resetTracking();
  LocalParticipant local;
  const GuidPrefix_t remote = makePrefix(0x40);
  local.addRemote(remote);
  local.cacheRemoteEndpoints(remote, "/topic");
  letTimePass();
  local.runExpiryPass();
  check(local.part.getRemoteParticipantCount() == 1 &&
            local.part.m_sedpAgent.getNumRemoteUnmatchedWriters() == 1,
        "expiry: a participant within its lease is kept with its endpoints");
  check(local.sedpPubWriter.removedParticipants == 0,
        "expiry: no proxy is removed for a live participant");
}

void testLeaseRefreshedAfterScanKeepsParticipant() {
  resetTracking();
  LocalParticipant local;
  const GuidPrefix_t remote = makePrefix(0x40);
  local.addRemote(remote);
  local.cacheRemoteEndpoints(remote, "/topic");
  local.setLease(remote, 0);
  letTimePass();
  // The scan has seen the participant expired. Before the removal takes the
  // SEDP lock, a HEARTBEAT from the participant arrives and renews its lease.
  setHook(SEDP, [&]() {
    local.setLease(remote, 100);
    local.part.addHeartbeat(remote);
  });
  local.runExpiryPass();
  check(!hookPending(),
        "setup: the refresh ran between the scan and the removal");
  check(local.part.getRemoteParticipantCount() == 1,
        "expiry: a lease refreshed after the scan keeps the participant");
  check(local.part.m_sedpAgent.getNumRemoteUnmatchedWriters() == 1 &&
            local.part.m_sedpAgent.getNumRemoteUnmatchedReaders() == 1,
        "expiry: the refreshed participant keeps its cached SEDP endpoints");
  check(local.sedpPubWriter.removedParticipants == 0,
        "expiry: the refreshed participant keeps its proxies");
  check(lockOrderViolations == 0 && recursiveLocks == 0,
        "expiry: the refresh path keeps the lock order");
}

void testConcurrentRefreshAndExpiry() {
  // Expiry passes run while another thread keeps refreshing the lease and
  // delivering SEDP data. The tracked mutexes catch any lock-order inversion.
  resetTracking();
  LocalParticipant local;
  const GuidPrefix_t remote = makePrefix(0x40);
  local.addRemote(remote);
  std::atomic<bool> stop{false};
  std::thread refresher([&]() {
    while (!stop) {
      local.part.addHeartbeat(remote);
      local.part.refreshRemoteParticipantLiveliness(remote);
      local.part.tryMatchDiscoveredEndpoints();
    }
  });
  for (int i = 0; i < 2000; ++i) {
    local.runExpiryPass();
  }
  stop = true;
  refresher.join();
  check(lockOrderViolations == 0 && recursiveLocks == 0,
        "expiry: concurrent refresh and expiry keep the lock order");
  check(local.part.getRemoteParticipantCount() == 1,
        "expiry: a participant refreshed throughout is never removed");
}

// ---- endpoint creation -----------------------------------------------------

void testWriterWithFailedAnnouncementIsNotAdded() {
  resetTracking();
  LocalParticipant local;
  const GuidPrefix_t remote = makePrefix(0x40);
  local.addRemote(remote);
  local.cacheRemoteEndpoints(remote, "/chatter");
  FakeWriter writer{
      makeGuid(local.prefix, 0x41, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY)};
  setTopic(writer.m_attributes, "/chatter");
  const int writersBefore = local.part.m_numWriters;

  local.sedpPubWriter.rejectChanges = true;
  check(local.part.addWriter(&writer) == nullptr,
        "creation: addWriter fails when SEDP does not accept the announcement");
  check(local.part.m_numWriters == writersBefore &&
            local.part.getWriter(writer.m_attributes.endpointGuid.entityId) ==
                nullptr,
        "creation: the writer is not registered");
  check(writer.matchedReaders == 0,
        "creation: the writer is not matched with the cached remote reader");

  local.sedpPubWriter.rejectChanges = false;
  check(local.part.addWriter(&writer) == &writer,
        "creation: the same writer is added once SEDP accepts it");
  check(local.part.m_numWriters == writersBefore + 1 &&
            local.sedpPubWriter.acceptedChanges == 1,
        "creation: one registration and one announcement");
  check(writer.matchedReaders == 1,
        "creation: the added writer is matched with the cached remote reader");
  check(lockOrderViolations == 0 && recursiveLocks == 0,
        "creation: writer creation keeps the lock order");
}

void testReaderWithFailedAnnouncementIsNotAdded() {
  resetTracking();
  LocalParticipant local;
  const GuidPrefix_t remote = makePrefix(0x40);
  local.addRemote(remote);
  local.cacheRemoteEndpoints(remote, "/chatter");
  FakeReader reader{
      makeGuid(local.prefix, 0x42, EntityKind_t::USER_DEFINED_READER_WITH_KEY)};
  setTopic(reader.m_attributes, "/chatter");
  const int readersBefore = local.part.m_numReaders;
  const Guid_t remoteWriter =
      makeGuid(remote, 0x21, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY);

  local.sedpSubWriter.rejectChanges = true;
  check(local.part.addReader(&reader) == nullptr,
        "creation: addReader fails when SEDP does not accept the announcement");
  check(local.part.m_numReaders == readersBefore &&
            local.part.getReader(reader.m_attributes.endpointGuid.entityId) ==
                nullptr,
        "creation: the reader is not registered");
  check(reader.matchedWriters == 0 &&
            local.part.lookupReaderByWriterGuid(remoteWriter) == nullptr,
        "creation: the reader is not matched and gets no mapping");

  local.sedpSubWriter.rejectChanges = false;
  check(local.part.addReader(&reader) == &reader,
        "creation: the same reader is added once SEDP accepts it");
  check(local.part.m_numReaders == readersBefore + 1 &&
            local.sedpSubWriter.acceptedChanges == 1,
        "creation: one registration and one announcement");
  check(reader.matchedWriters == 1 &&
            local.part.lookupReaderByWriterGuid(remoteWriter) == &reader,
        "creation: the added reader is matched and mapped");
}

void testFullParticipantRejectsWithoutAnnouncing() {
  resetTracking();
  LocalParticipant local;
  std::vector<std::unique_ptr<FakeWriter>> writers;
  uint8_t key = 0x50;
  while (!local.part.isWritersFull()) {
    writers.push_back(std::make_unique<FakeWriter>(
        makeGuid(local.prefix, key++, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY)));
    setTopic(writers.back()->m_attributes, "/fill");
    local.part.addWriter(writers.back().get());
  }
  const int announced = local.sedpPubWriter.acceptedChanges;
  FakeWriter extra{
      makeGuid(local.prefix, key, EntityKind_t::USER_DEFINED_WRITER_WITH_KEY)};
  setTopic(extra.m_attributes, "/fill");
  check(local.part.addWriter(&extra) == nullptr,
        "creation: addWriter fails when the participant has no free slot");
  check(local.sedpPubWriter.acceptedChanges == announced,
        "creation: no announcement is sent for a writer that cannot be registered");
}

}  // namespace

int main() {
  testExpiredParticipantIsRemovedCompletely();
  testLiveParticipantIsKept();
  testLeaseRefreshedAfterScanKeepsParticipant();
  testConcurrentRefreshAndExpiry();
  testWriterWithFailedAnnouncementIsNotAdded();
  testReaderWithFailedAnnouncementIsNotAdded();
  testFullParticipantRejectsWithoutAnnouncing();
  std::printf("Discovery cleanup: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
