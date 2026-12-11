/* Host-side tests for the built-in participant-message (liveliness) wire
 * format: ParticipantMessageData encoding and DATA payload location with
 * inline QoS. */

#include "rtps/messages/DataSubmessageBody.h"
#include "rtps/messages/ParticipantMessage.h"

#include <array>
#include <cstdio>
#include <cstring>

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

rtps::GuidPrefix_t makePrefix(uint8_t seed) {
  rtps::GuidPrefix_t prefix{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    prefix.id[i] = static_cast<uint8_t>(seed + i);
  }
  return prefix;
}

void testRoundTrip() {
  const auto prefix = makePrefix(0x10);
  std::array<uint8_t, rtps::PARTICIPANT_MESSAGE_SIZE> buffer{};
  check(rtps::serializeParticipantMessage(
            prefix, rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC, buffer.data(),
            buffer.size()),
        "serialize AUTOMATIC participant message");
  check(buffer[16] == 0 && buffer[17] == 0 && buffer[18] == 0 &&
            buffer[19] == 1,
        "AUTOMATIC kind octets are 00 00 00 01");
  rtps::GuidPrefix_t parsed{};
  uint32_t kind = 0;
  check(rtps::parseParticipantMessage(buffer.data(), buffer.size(), parsed,
                                      kind) &&
            parsed.id == prefix.id &&
            kind == rtps::PARTICIPANT_MESSAGE_KIND_AUTOMATIC,
        "parse returns the prefix and kind");
  check(!rtps::serializeParticipantMessage(prefix, 1, buffer.data(), 10),
        "serialize refuses a short buffer");
  check(!rtps::parseParticipantMessage(buffer.data(), 19, parsed, kind),
        "parse refuses a truncated message");
}

void testKindMapping() {
  uint32_t livelinessKind = 99;
  check(rtps::livelinessKindAssertedBy(1, livelinessKind) &&
            livelinessKind == 0,
        "AUTOMATIC message asserts AUTOMATIC Writers");
  check(rtps::livelinessKindAssertedBy(2, livelinessKind) &&
            livelinessKind == 1,
        "MANUAL_BY_PARTICIPANT message asserts MANUAL_BY_PARTICIPANT Writers");
  check(!rtps::livelinessKindAssertedBy(0, livelinessKind) &&
            !rtps::livelinessKindAssertedBy(3, livelinessKind),
        "unknown message kinds assert nothing");
}

constexpr uint8_t kFlagsLittleEndian = 0x01;
constexpr uint8_t kFlagInlineQos = 0x02;
constexpr uint8_t kFlagData = 0x04;

void testPayloadWithInlineQos() {
  // DATA body (little endian): extraFlags, octetsToInlineQos=16, readerId,
  // writerId, writerSN, then PID_KEY_HASH(16) + PID_SENTINEL, then payload.
  std::array<uint8_t, 4 + 16 + 4 + 16 + 4 + 24> body{};
  body[2] = 16;
  size_t offset = 4 + 16;
  body[offset] = 0x70; // PID_KEY_HASH 0x0070
  body[offset + 2] = 16;
  body[offset + 4] = 0xab;
  offset += 4 + 16;
  body[offset] = 0x01; // PID_SENTINEL
  offset += 4;
  const auto prefix = makePrefix(0x40);
  rtps::serializeParticipantMessage(prefix, 1, body.data() + offset, 24);

  rtps::DataSubmessageBody parsedBody;
  check(rtps::parseDataSubmessageBody(
            body.data(), body.size(),
            kFlagsLittleEndian | kFlagInlineQos | kFlagData, parsedBody) &&
            parsedBody.payload == body.data() + offset &&
            parsedBody.payloadSize == 24,
        "payload located after inline QoS");
  check(parsedBody.hasKeyHash && parsedBody.keyHash[0] == 0xab &&
            parsedBody.changeKind() == rtps::ChangeKind_t::ALIVE,
        "key hash read from inline QoS; no status info means ALIVE");
  rtps::GuidPrefix_t parsed{};
  uint32_t kind = 0;
  check(rtps::parseParticipantMessage(parsedBody.payload,
                                      parsedBody.payloadSize, parsed, kind) &&
            parsed.id == prefix.id,
        "participant message parsed after inline QoS");

  check(rtps::parseDataSubmessageBody(body.data(), 4 + 16 + 24,
                                      kFlagsLittleEndian | kFlagData,
                                      parsedBody) &&
            parsedBody.payload == body.data() + 20 && !parsedBody.hasKeyHash,
        "payload located without inline QoS");
  check(!rtps::parseDataSubmessageBody(
            body.data(), 4 + 16 + 4 + 8,
            kFlagsLittleEndian | kFlagInlineQos | kFlagData, parsedBody),
        "truncated inline QoS parameter is rejected");
  std::array<uint8_t, 4 + 16 + 4> noSentinel{};
  noSentinel[2] = 16;
  noSentinel[20] = 0x70;
  check(!rtps::parseDataSubmessageBody(
            noSentinel.data(), noSentinel.size(),
            kFlagsLittleEndian | kFlagInlineQos | kFlagData, parsedBody),
        "inline QoS without a sentinel is rejected");
  std::array<uint8_t, 8> badOffset{};
  badOffset[2] = 200;
  check(!rtps::parseDataSubmessageBody(badOffset.data(), badOffset.size(),
                                       kFlagsLittleEndian | kFlagData,
                                       parsedBody),
        "octetsToInlineQos past the body is rejected");
}

void testDisposedInstance() {
  // A disposed and unregistered SEDP endpoint as Fast DDS announces it:
  // inline QoS with the key hash and status info, no payload (D=0, K=0).
  std::array<uint8_t, 4 + 16 + 4 + 16 + 4 + 4 + 4> body{};
  body[2] = 16;
  size_t offset = 4 + 16;
  body[offset] = 0x70; // PID_KEY_HASH
  body[offset + 2] = 16;
  body[offset + 4 + 15] = 0x03; // last octet of the key hash
  offset += 4 + 16;
  body[offset] = 0x71; // PID_STATUS_INFO
  body[offset + 2] = 4;
  body[offset + 4 + 3] = 0x03; // disposed | unregistered, in the last octet
  offset += 4 + 4;
  body[offset] = 0x01; // PID_SENTINEL

  rtps::DataSubmessageBody parsedBody;
  check(rtps::parseDataSubmessageBody(body.data(), body.size(),
                                      kFlagsLittleEndian | kFlagInlineQos,
                                      parsedBody),
        "a disposal without payload is well formed");
  check(parsedBody.changeKind() == rtps::ChangeKind_t::NOT_ALIVE_DISPOSED &&
            parsedBody.hasKeyHash && parsedBody.keyHash[15] == 0x03 &&
            parsedBody.payload == nullptr && parsedBody.payloadSize == 0,
        "status info marks the instance disposed and the key hash names it");

  body[4 + 16 + 4 + 16 + 4 + 3] = 0x02;
  check(rtps::parseDataSubmessageBody(body.data(), body.size(),
                                      kFlagsLittleEndian | kFlagInlineQos,
                                      parsedBody) &&
            parsedBody.changeKind() ==
                rtps::ChangeKind_t::NOT_ALIVE_UNREGISTERED,
        "unregistered only is reported as unregistered");
}

constexpr uint8_t kFlagKey = 0x08;

void testEdgeCases() {
  rtps::DataSubmessageBody parsedBody;

  // Big endian (E=0): octetsToInlineQos, PIDs and lengths are big endian;
  // StatusInfo stays an octet array with the flags in its last octet.
  std::array<uint8_t, 4 + 16 + 4 + 16 + 4 + 4 + 4> big{};
  big[3] = 16;
  size_t offset = 4 + 16;
  big[offset + 1] = 0x70;
  big[offset + 3] = 16;
  big[offset + 4] = 0xcd;
  offset += 4 + 16;
  big[offset + 1] = 0x71;
  big[offset + 3] = 4;
  big[offset + 4 + 3] = 0x01;
  offset += 4 + 4;
  big[offset + 1] = 0x01;
  check(rtps::parseDataSubmessageBody(big.data(), big.size(), kFlagInlineQos,
                                      parsedBody) &&
            parsedBody.hasKeyHash && parsedBody.keyHash[0] == 0xcd &&
            parsedBody.changeKind() == rtps::ChangeKind_t::NOT_ALIVE_DISPOSED,
        "big-endian inline QoS: key hash and disposed status read");

  // A key hash parameter shorter than 16 octets is skipped, not read past.
  std::array<uint8_t, 4 + 16 + 4 + 8 + 4> shortKey{};
  shortKey[2] = 16;
  shortKey[20] = 0x70;
  shortKey[22] = 8;
  shortKey[24] = 0xee;
  shortKey[32] = 0x01;
  check(rtps::parseDataSubmessageBody(shortKey.data(), shortKey.size(),
                                      kFlagsLittleEndian | kFlagInlineQos,
                                      parsedBody) &&
            !parsedBody.hasKeyHash,
        "a key hash shorter than 16 octets is ignored");

  // A parameter length that is not a multiple of 4 is followed exactly, and
  // one that runs past the body is rejected.
  std::array<uint8_t, 4 + 16 + 4 + 3 + 4> oddLength{};
  oddLength[2] = 16;
  oddLength[20] = 0x99;
  oddLength[22] = 3;
  oddLength[27] = 0x01;
  check(rtps::parseDataSubmessageBody(oddLength.data(), oddLength.size(),
                                      kFlagsLittleEndian | kFlagInlineQos,
                                      parsedBody),
        "an unknown parameter of odd length is skipped");
  oddLength[22] = 4;
  check(!rtps::parseDataSubmessageBody(oddLength.data(), oddLength.size(),
                                       kFlagsLittleEndian | kFlagInlineQos,
                                       parsedBody),
        "a parameter running into the end of the body is rejected");

  // K flag without D flag: the payload is the serialized key. Without a
  // status it is no sample (INVALID); with one it is the status change.
  std::array<uint8_t, 4 + 16 + 20> keyOnly{};
  keyOnly[2] = 16;
  check(rtps::parseDataSubmessageBody(keyOnly.data(), keyOnly.size(),
                                      kFlagsLittleEndian | kFlagKey,
                                      parsedBody) &&
            parsedBody.keyOnly && parsedBody.payloadSize == 20 &&
            parsedBody.changeKind() == rtps::ChangeKind_t::INVALID,
        "key-only DATA without status is not an ALIVE sample");
  check(rtps::parseDataSubmessageBody(keyOnly.data(), keyOnly.size(),
                                      kFlagsLittleEndian | kFlagData,
                                      parsedBody) &&
            !parsedBody.keyOnly &&
            parsedBody.changeKind() == rtps::ChangeKind_t::ALIVE,
        "DATA with the D flag is an ALIVE sample");

  std::array<uint8_t, 4 + 16 + 4 + 4 + 4 + 20> keyDisposed{};
  keyDisposed[2] = 16;
  keyDisposed[20] = 0x71;
  keyDisposed[22] = 4;
  keyDisposed[27] = 0x01;
  keyDisposed[28] = 0x01;
  check(rtps::parseDataSubmessageBody(
            keyDisposed.data(), keyDisposed.size(),
            kFlagsLittleEndian | kFlagInlineQos | kFlagKey, parsedBody) &&
            parsedBody.changeKind() == rtps::ChangeKind_t::NOT_ALIVE_DISPOSED &&
            !parsedBody.hasKeyHash && parsedBody.payloadSize == 20,
        "key-only disposal without key hash is still a disposal");
}

}  // namespace

int main() {
  testRoundTrip();
  testKindMapping();
  testPayloadWithInlineQos();
  testDisposedInstance();
  testEdgeCases();
  std::printf("Participant message: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
