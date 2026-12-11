/* Host-side tests for reading a disposed SEDP endpoint: the key hash, or the
 * serialized key when there is no key hash, names the endpoint, and only its
 * own participant may dispose it. */

#include "rtps/discovery/EndpointDisposal.h"

#include <array>
#include <cstdio>
#include <vector>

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

std::array<uint8_t, 16> keyHashOf(const rtps::GuidPrefix_t &prefix) {
  std::array<uint8_t, 16> keyHash{};
  for (size_t i = 0; i < prefix.id.size(); ++i) {
    keyHash[i] = prefix.id[i];
  }
  keyHash[12] = 0x00;
  keyHash[13] = 0x00;
  keyHash[14] = 0x12;
  keyHash[15] = 0x03; // user-defined writer without key
  return keyHash;
}

void testDisposalNamesEndpoint() {
  const auto prefix = makePrefix(0x10);
  const auto keyHash = keyHashOf(prefix);
  rtps::Guid_t guid{};
  check(rtps::disposedEndpointGuid(rtps::ChangeKind_t::NOT_ALIVE_DISPOSED,
                                   keyHash.data(), prefix, guid),
        "a disposal from the owning participant is accepted");
  check(guid.prefix == prefix && guid.entityId.entityKey[2] == 0x12 &&
            guid.entityId.entityKind ==
                rtps::EntityKind_t::USER_DEFINED_WRITER_WITHOUT_KEY,
        "the key hash gives the endpoint GUID");
  check(rtps::disposedEndpointGuid(
            rtps::ChangeKind_t::NOT_ALIVE_UNREGISTERED, keyHash.data(),
            prefix, guid),
        "an unregistration also removes the endpoint");
}

void testNotADisposal() {
  const auto prefix = makePrefix(0x10);
  const auto keyHash = keyHashOf(prefix);
  rtps::Guid_t guid{};
  check(!rtps::disposedEndpointGuid(rtps::ChangeKind_t::ALIVE,
                                    keyHash.data(), prefix, guid),
        "an alive change is not a disposal");
  check(!rtps::disposedEndpointGuid(rtps::ChangeKind_t::NOT_ALIVE_DISPOSED,
                                    nullptr, prefix, guid),
        "a disposal without key hash is ignored");
  check(!rtps::disposedEndpointGuid(rtps::ChangeKind_t::NOT_ALIVE_DISPOSED,
                                    keyHash.data(), makePrefix(0x20), guid),
        "a participant cannot dispose another participant's endpoint");
  check(!rtps::disposedEndpointGuid(rtps::ChangeKind_t::INVALID,
                                    keyHash.data(), prefix, guid),
        "a key-only change without status is not a disposal");
}

// A serialized SEDP key: PL_CDR encapsulation, an optional parameter before
// PID_ENDPOINT_GUID, then PID_SENTINEL.
std::vector<uint8_t> serializedKey(bool littleEndian,
                                   const std::array<uint8_t, 16> &guid,
                                   bool otherParameterFirst = false,
                                   uint16_t guidLength = 16) {
  std::vector<uint8_t> out{0x00, static_cast<uint8_t>(littleEndian ? 0x03 : 0x02),
                           0x00, 0x00};
  auto put16 = [&](uint16_t v) {
    if (littleEndian) {
      out.push_back(static_cast<uint8_t>(v & 0xff));
      out.push_back(static_cast<uint8_t>(v >> 8));
    } else {
      out.push_back(static_cast<uint8_t>(v >> 8));
      out.push_back(static_cast<uint8_t>(v & 0xff));
    }
  };
  if (otherParameterFirst) {
    put16(0x0005); // PID_TOPIC_NAME, ignored
    put16(4);
    out.insert(out.end(), {1, 2, 3, 4});
  }
  put16(0x005a); // PID_ENDPOINT_GUID
  put16(guidLength);
  for (uint16_t i = 0; i < guidLength && i < guid.size(); ++i) {
    out.push_back(guid[i]);
  }
  put16(0x0001); // PID_SENTINEL
  put16(0);
  return out;
}

void testSerializedKey() {
  const auto prefix = makePrefix(0x10);
  const auto guid = keyHashOf(prefix);
  std::array<uint8_t, 16> key{};

  auto le = serializedKey(true, guid);
  check(rtps::endpointGuidFromSerializedKey(le.data(), le.size(), key) &&
            key == guid,
        "little-endian serialized key gives the endpoint GUID");
  auto be = serializedKey(false, guid, true);
  key = {};
  check(rtps::endpointGuidFromSerializedKey(be.data(), be.size(), key) &&
            key == guid,
        "big-endian key with another parameter first gives the GUID");

  rtps::Guid_t endpoint{};
  check(rtps::endpointGuidFromSerializedKey(le.data(), le.size(), key) &&
            rtps::disposedEndpointGuid(rtps::ChangeKind_t::NOT_ALIVE_DISPOSED,
                                       key.data(), prefix, endpoint) &&
            endpoint.prefix == prefix,
        "a disposal with a serialized key and no key hash is applied");

  auto shortGuid = serializedKey(true, guid, false, 8);
  check(!rtps::endpointGuidFromSerializedKey(shortGuid.data(),
                                             shortGuid.size(), key),
        "a GUID parameter shorter than 16 octets is rejected");
  auto truncated = serializedKey(true, guid);
  truncated.resize(4 + 4 + 10);
  check(!rtps::endpointGuidFromSerializedKey(truncated.data(),
                                             truncated.size(), key),
        "a parameter running past the payload is rejected");
  auto plainCdr = serializedKey(true, guid);
  plainCdr[1] = 0x01; // CDR_LE, not a parameter list
  check(!rtps::endpointGuidFromSerializedKey(plainCdr.data(),
                                             plainCdr.size(), key),
        "a payload that is not a parameter list is rejected");
  std::vector<uint8_t> noGuid{0x00, 0x03, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
  check(!rtps::endpointGuidFromSerializedKey(noGuid.data(), noGuid.size(),
                                             key),
        "a key without PID_ENDPOINT_GUID is rejected");
  check(!rtps::endpointGuidFromSerializedKey(nullptr, 0, key),
        "an empty payload is rejected");
}

}  // namespace

int main() {
  testDisposalNamesEndpoint();
  testNotADisposal();
  testSerializedKey();
  std::printf("Endpoint disposal: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
