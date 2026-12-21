/* Host tests for the source timestamp (INFO_TS) a StatefulWriter sends with
 * each DATA and DATA_FRAG.
 *
 * A Fast DDS reader orders the samples it keeps by source timestamp, not by
 * sequence number. The timestamp must therefore be the time the sample was
 * written, at sub-second resolution, and a repair sent after an ACKNACK must
 * carry the same timestamp as the first send; otherwise the repaired sample
 * is delivered after samples written later.
 *
 * The real Domain, Participant and StatefulWriter run against the host lwIP
 * of tests/support: every datagram is captured instead of sent.
 */
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

#define private public
#define protected public
#include "rtps/entities/Domain.h"
#include "rtps/entities/Participant.h"
#include "rtps/entities/Writer.h"
#include "rtps/utils/sysFunctions.h"
#undef private
#undef protected

#include "host_lwip.h"

using namespace host_lwip;

// An app gets it from mros2.cpp, which this test does not link.
namespace rtps {
namespace Config {
std::array<uint8_t, 4> IP_ADDRESS{{127, 0, 0, 1}};
}
}  // namespace rtps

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

constexpr uint8_t SUBMESSAGE_INFO_TS = 0x09;
constexpr uint8_t SUBMESSAGE_DATA = 0x15;
constexpr uint8_t SUBMESSAGE_DATA_FRAG = 0x16;
constexpr uint8_t FLAG_INVALIDATE_TS = 0x02;
constexpr uint64_t FRACTION_PER_SECOND = uint64_t{1} << 32;
// A repair is requested this long after the first send, so a timestamp taken
// at send time would differ from the original even at one-second resolution.
constexpr uint32_t REPAIR_DELAY_MS = 1100;
constexpr uint16_t FRAGMENT = 100;
constexpr uint32_t FRAGMENTS = 3;

struct Sent {
  uint8_t kind;  // SUBMESSAGE_DATA or SUBMESSAGE_DATA_FRAG
  uint64_t sequence;
  bool hasTimestamp;
  int32_t seconds;
  uint32_t fraction;
};

uint32_t read32(const std::vector<uint8_t> &bytes, size_t at, bool little) {
  return little ? static_cast<uint32_t>(bytes[at] | (bytes[at + 1] << 8) |
                                        (bytes[at + 2] << 16) |
                                        (static_cast<uint32_t>(bytes[at + 3]) << 24))
                : static_cast<uint32_t>((static_cast<uint32_t>(bytes[at]) << 24) |
                                        (bytes[at + 1] << 16) |
                                        (bytes[at + 2] << 8) | bytes[at + 3]);
}

bool sameEntity(const uint8_t *bytes, const rtps::EntityId_t &id) {
  return bytes[0] == id.entityKey[0] && bytes[1] == id.entityKey[1] &&
         bytes[2] == id.entityKey[2] &&
         bytes[3] == static_cast<uint8_t>(id.entityKind);
}

// DATA and DATA_FRAG of one writer, with the INFO_TS in force for each.
std::vector<Sent> sentByWriter(const rtps::EntityId_t &writerId) {
  std::vector<Sent> sent;
  for (const auto &datagram : capturedCopy()) {
    const auto &bytes = datagram.bytes;
    bool hasTimestamp = false;
    int32_t seconds = 0;
    uint32_t fraction = 0;
    size_t offset = 20;  // RTPS header
    while (offset + 4 <= bytes.size()) {
      const uint8_t id = bytes[offset];
      const uint8_t flags = bytes[offset + 1];
      const bool little = (flags & 0x01) != 0;
      const uint16_t declared =
          little ? static_cast<uint16_t>(bytes[offset + 2] | (bytes[offset + 3] << 8))
                 : static_cast<uint16_t>((bytes[offset + 2] << 8) | bytes[offset + 3]);
      const size_t body = offset + 4;
      // octetsToNextHeader 0: the last submessage extends to the end.
      const size_t length = declared != 0 ? declared : bytes.size() - body;
      if (body + length > bytes.size()) {
        break;
      }
      if (id == SUBMESSAGE_INFO_TS) {
        hasTimestamp = (flags & FLAG_INVALIDATE_TS) == 0 && length >= 8;
        if (hasTimestamp) {
          seconds = static_cast<int32_t>(read32(bytes, body, little));
          fraction = read32(bytes, body + 4, little);
        }
      } else if ((id == SUBMESSAGE_DATA || id == SUBMESSAGE_DATA_FRAG) &&
                 length >= 20 && sameEntity(&bytes[body + 8], writerId)) {
        // extraFlags(2) octetsToInlineQos(2) readerId(4) writerId(4) writerSN(8)
        const uint64_t high = read32(bytes, body + 12, little);
        const uint64_t low = read32(bytes, body + 16, little);
        sent.push_back({id, (high << 32) | low, hasTimestamp, seconds, fraction});
      }
      if (declared == 0) {
        break;
      }
      offset = body + length;
    }
  }
  return sent;
}

// The timestamp in milliseconds, rounded to the nearest one.
uint64_t timestampMs(const Sent &sent) {
  return static_cast<uint64_t>(sent.seconds) * 1000 +
         (static_cast<uint64_t>(sent.fraction) * 1000 + FRACTION_PER_SECOND / 2) /
             FRACTION_PER_SECOND;
}

bool sameTimestamp(const Sent &a, const Sent &b) {
  return a.hasTimestamp && b.hasTimestamp && a.seconds == b.seconds &&
         a.fraction == b.fraction;
}

// Waits until the millisecond clock is well inside a second, so a timestamp
// truncated to whole seconds cannot pass the window checks by chance.
void waitForMidSecond() {
  while (sys_now() % 1000 < 200 || sys_now() % 1000 > 700) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

rtps::GuidPrefix_t remotePrefix() {
  rtps::GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(0x40 + i);
  }
  return prefix;
}

rtps::ReaderProxy remoteReader() {
  rtps::LocatorIPv4 locator;
  locator.kind = rtps::LocatorKind_t::LOCATOR_KIND_UDPv4;
  locator.address = {127, 0, 0, 2};
  locator.port = 7411;
  return rtps::ReaderProxy(
      rtps::Guid_t{remotePrefix(), rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_READER},
      locator, rtps::ReliabilityKind_t::RELIABLE,
      rtps::DurabilityKind_t::TRANSIENT_LOCAL);
}

// The remote reader asks for one sequence number again.
void requestRepair(rtps::Writer *writer, uint64_t sequence, int32_t count) {
  rtps::SubmessageAckNack ackNack{};
  ackNack.readerId = rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_READER;
  ackNack.writerId = rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER;
  ackNack.readerSNState.base = {static_cast<int32_t>(sequence >> 32),
                                static_cast<uint32_t>(sequence)};
  ackNack.readerSNState.numBits = 1;
  ackNack.readerSNState.bitMap[0] = uint32_t{1} << 31;
  ackNack.count = {count};
  writer->onNewAckNack(ackNack, remotePrefix());
}

struct Fixture {
  rtps::Domain *domain = nullptr;
  rtps::Participant *participant = nullptr;
  rtps::Writer *writer = nullptr;

  Fixture() {
    resetTasks({});
    domain = new rtps::Domain();
    participant = domain->createParticipant();
    if (participant != nullptr) {
      writer = participant->m_participantMessageWriter;
      writer->setHistoryDepth(4);
      writer->addNewMatchedReader(remoteReader());
    }
    clearCaptured();
  }
  ~Fixture() {
    domain->m_threadPool.clearQueues();
    delete domain;
  }
};

// ---- tests -----------------------------------------------------------------

void testMillisecondsToRtpsTime() {
  struct Case {
    uint32_t ms;
    int32_t seconds;
    uint32_t fraction;
  };
  // fraction = (ms % 1000) * 2^32 / 1000, rounded down.
  const Case cases[] = {
      {0, 0, 0},
      {1, 0, 4294967},
      {500, 0, 0x80000000u},
      {999, 0, 4290672328u},
      {1000, 1, 0},
      {1500, 1, 0x80000000u},
      {0x80000000u, 2147483, 2783138807u},  // 2^31 ms: seconds stay positive
      {0xFFFFFFFFu, 4294967, 1267015352u},
  };
  bool allExact = true;
  for (const auto &c : cases) {
    const rtps::Time_t time = rtps::Time_t::fromMilliseconds(c.ms);
    if (time.seconds != c.seconds || time.fraction != c.fraction) {
      allExact = false;
      std::printf("  %u ms -> %d s + %u, expected %d s + %u\n", c.ms,
                  time.seconds, time.fraction, c.seconds, c.fraction);
    }
  }
  check(allExact, "Time_t::fromMilliseconds(): exact seconds and fraction, "
                  "including past 2^31 ms");
}

void testCurrentTimeStampHasMilliseconds() {
  waitForMidSecond();
  const uint32_t before = sys_now();
  const rtps::Time_t now = rtps::getCurrentTimeStamp();
  const uint32_t after = sys_now();
  const Sent asSent{SUBMESSAGE_DATA, 0, true, now.seconds, now.fraction};
  const uint64_t ms = timestampMs(asSent);
  check(ms + 1 >= before && ms <= after + 1,
        "getCurrentTimeStamp(): seconds and fraction give the current millisecond");
}

void testDataCarriesTheWriteTime() {
  Fixture fixture;
  check(fixture.writer != nullptr, "setup: participant message writer");
  if (fixture.writer == nullptr) {
    return;
  }
  const uint8_t payload[24] = {};
  waitForMidSecond();
  const uint32_t before = sys_now();
  const bool added = fixture.writer->newChange(rtps::ChangeKind_t::ALIVE, payload,
                                               sizeof(payload)) != nullptr;
  const uint32_t after = sys_now();
  // Sent later than written: the timestamp must still be the write time.
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  fixture.writer->progress();
  const auto sent = sentByWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  check(added && sent.size() == 1 && sent[0].kind == SUBMESSAGE_DATA &&
            sent[0].hasTimestamp,
        "DATA: sent once with an INFO_TS");
  if (sent.size() != 1) {
    return;
  }
  const uint64_t ms = timestampMs(sent[0]);
  check(ms + 1 >= before && ms <= after + 1,
        "DATA: INFO_TS is the time the change was written, to the millisecond");

  std::this_thread::sleep_for(std::chrono::milliseconds(REPAIR_DELAY_MS));
  clearCaptured();
  requestRepair(fixture.writer, sent[0].sequence, 1);
  const auto repair = sentByWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  check(repair.size() == 1 && repair[0].sequence == sent[0].sequence,
        "DATA repair: the requested change is sent again");
  check(repair.size() == 1 && sameTimestamp(repair[0], sent[0]),
        "DATA repair: INFO_TS equals the one of the first send");
}

void testDataFragCarriesTheWriteTime() {
  Fixture fixture;
  if (fixture.writer == nullptr) {
    check(false, "setup: participant message writer");
    return;
  }
  // Three fragments of 100 bytes, produced by a serializer callback.
  static uint8_t sample[FRAGMENT * FRAGMENTS] = {};
  static uint32_t nextFragment = 0;
  auto serializer = [](rtps::CacheChange::SerializerOperation operation) {
    if (operation == rtps::CacheChange::SerializerOperation::RESET) {
      nextFragment = 0;
      return rtps::CacheChange::SerializedBuf{nullptr, 0};
    }
    if (nextFragment == FRAGMENTS) {
      return rtps::CacheChange::SerializedBuf{nullptr, 0};
    }
    return rtps::CacheChange::SerializedBuf{&sample[FRAGMENT * nextFragment++],
                                            FRAGMENT};
  };
  waitForMidSecond();
  const uint32_t before = sys_now();
  const bool added =
      fixture.writer->newChangeCallback(rtps::ChangeKind_t::ALIVE, serializer,
                                        sizeof(sample)) != nullptr;
  const uint32_t after = sys_now();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  fixture.writer->progress();
  const auto sent = sentByWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  bool allFragments = added && sent.size() == FRAGMENTS;
  for (const auto &fragment : sent) {
    allFragments = allFragments && fragment.kind == SUBMESSAGE_DATA_FRAG &&
                   sameTimestamp(fragment, sent[0]);
  }
  check(allFragments, "DATA_FRAG: every fragment carries the same INFO_TS");
  if (sent.empty()) {
    return;
  }
  const uint64_t ms = timestampMs(sent[0]);
  check(ms + 1 >= before && ms <= after + 1,
        "DATA_FRAG: INFO_TS is the time the change was written, to the millisecond");

  std::this_thread::sleep_for(std::chrono::milliseconds(REPAIR_DELAY_MS));
  clearCaptured();
  requestRepair(fixture.writer, sent[0].sequence, 1);
  const auto repair = sentByWriter(rtps::ENTITYID_P2P_BUILTIN_PARTICIPANT_MESSAGE_WRITER);
  bool repairSame = repair.size() == FRAGMENTS;
  for (const auto &fragment : repair) {
    repairSame = repairSame && sameTimestamp(fragment, sent[0]);
  }
  check(repairSame, "DATA_FRAG repair: every fragment carries the original INFO_TS");
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  testNetif.ip_addr = rtps::transformIP4ToU32(127, 0, 0, 1);
  testNetif.netmask = rtps::transformIP4ToU32(255, 0, 0, 0);

  testMillisecondsToRtpsTime();
  testCurrentTimeStampHasMilliseconds();
  testDataCarriesTheWriteTime();
  testDataFragCarriesTheWriteTime();

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
