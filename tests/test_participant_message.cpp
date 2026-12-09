/* Host-side tests for the built-in participant-message (liveliness) wire
 * format: ParticipantMessageData encoding and DATA payload location with
 * inline QoS. */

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

void testPayloadWithInlineQos() {
  // DATA body (little endian): extraFlags, octetsToInlineQos=16, readerId,
  // writerId, writerSN, then PID_KEY_HASH(16) + PID_SENTINEL, then payload.
  std::array<uint8_t, 4 + 16 + 4 + 16 + 4 + 24> body{};
  body[2] = 16;
  size_t offset = 4 + 16;
  body[offset] = 0x70; // PID_KEY_HASH 0x0070
  body[offset + 2] = 16;
  offset += 4 + 16;
  body[offset] = 0x01; // PID_SENTINEL
  offset += 4;
  const auto prefix = makePrefix(0x40);
  rtps::serializeParticipantMessage(prefix, 1, body.data() + offset, 24);

  const uint8_t *payload = nullptr;
  size_t payloadSize = 0;
  check(rtps::locateDataPayload(body.data(), body.size(), true, true, payload,
                                payloadSize) &&
            payload == body.data() + offset && payloadSize == 24,
        "payload located after inline QoS");
  rtps::GuidPrefix_t parsed{};
  uint32_t kind = 0;
  check(rtps::parseParticipantMessage(payload, payloadSize, parsed, kind) &&
            parsed.id == prefix.id,
        "participant message parsed after inline QoS");

  check(rtps::locateDataPayload(body.data(), 4 + 16 + 24, true, false,
                                payload, payloadSize) &&
            payload == body.data() + 20,
        "payload located without inline QoS");
  check(!rtps::locateDataPayload(body.data(), 4 + 16 + 4 + 8, true, true,
                                 payload, payloadSize),
        "truncated inline QoS parameter is rejected");
  std::array<uint8_t, 4 + 16 + 4> noSentinel{};
  noSentinel[2] = 16;
  noSentinel[20] = 0x70;
  check(!rtps::locateDataPayload(noSentinel.data(), noSentinel.size(), true,
                                 true, payload, payloadSize),
        "inline QoS without a sentinel is rejected");
  std::array<uint8_t, 8> badOffset{};
  badOffset[2] = 200;
  check(!rtps::locateDataPayload(badOffset.data(), badOffset.size(), true,
                                 false, payload, payloadSize),
        "octetsToInlineQos past the body is rejected");
}

}  // namespace

int main() {
  testRoundTrip();
  testKindMapping();
  testPayloadWithInlineQos();
  std::printf("Participant message: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
