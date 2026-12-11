/* Host-side tests for reading a disposed SEDP endpoint: the key hash names
 * the endpoint, and only its own participant may dispose it. */

#include "rtps/discovery/EndpointDisposal.h"

#include <array>
#include <cstdio>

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

}  // namespace

int main() {
  testDisposalNamesEndpoint();
  testNotADisposal();
  std::printf("Endpoint disposal: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
