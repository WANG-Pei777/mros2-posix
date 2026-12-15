/* Checks shared by the message serializer tests. They go through
 * mros2::serializeBody(), the function publish() uses. */
#ifndef TEST_SERIALIZER_CHECKS_H
#define TEST_SERIALIZER_CHECKS_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "mros2/serialized_sample.h"

namespace serializer_checks
{

constexpr uint8_t kGuard = 0xA5;
constexpr uint32_t kHeader = 4; // CDR encapsulation header

// Returns an empty string if message passes, otherwise what failed:
//  - serializeRawTo() writes the bytes copyToBuf() and memAlign() write,
//    then zero padding up to the size calcTotalSize() reports, and nothing
//    after it;
//  - for every smaller capacity it refuses the sample and leaves every byte
//    from the capacity on untouched.
template <class T>
std::string boundedSerializerProblem(T message)
{
  const uint32_t reported = message.calcTotalSize();
  if (reported < kHeader) {
    return "calcTotalSize() below the header size";
  }
  const uint32_t body = reported - kHeader;

  std::vector<uint8_t> legacy(body + 64, kGuard);
  message.cntPub = 0;
  message.copyToBuf(legacy.data());
  message.memAlign(legacy.data());
  const uint32_t legacyWritten = message.getTotalSize();
  // The 1- and 2-byte std_msgs headers have an empty memAlign(), so
  // copyToBuf() leaves out the final padding that calcTotalSize() counts.
  if (legacyWritten > body || body - legacyWritten > 3) {
    return "copyToBuf() wrote " + std::to_string(legacyWritten) +
           " bytes, calcTotalSize() reported " + std::to_string(body);
  }

  if (!mros2::HasBoundedSerializer<T>::value) {
    return "the header has no serializeRawTo()";
  }
  std::vector<uint8_t> bounded(body + 64, kGuard);
  const mros2::SerializedBody exact =
      mros2::serializeBody(message, bounded.data(), body);
  if (!exact.fit || exact.written != body) {
    return "serializeRawTo() did not fill exactly the reported size";
  }
  if (!std::equal(legacy.begin(), legacy.begin() + legacyWritten,
                  bounded.begin())) {
    return "serializeRawTo() wrote other bytes than copyToBuf()";
  }
  for (uint32_t i = legacyWritten; i < body; ++i) {
    if (bounded[i] != 0) {
      return "the final padding is not zero";
    }
  }
  for (std::size_t i = body; i < bounded.size(); ++i) {
    if (bounded[i] != kGuard) {
      return "wrote past the reported size";
    }
  }

  for (uint32_t capacity = 0; capacity < body; ++capacity) {
    std::vector<uint8_t> small(body + 64, kGuard);
    const mros2::SerializedBody refused =
        mros2::serializeBody(message, small.data(), capacity);
    if (refused.fit) {
      return "accepted a capacity of " + std::to_string(capacity) +
             " bytes for a " + std::to_string(body) + "-byte body";
    }
    for (std::size_t i = capacity; i < small.size(); ++i) {
      if (small[i] != kGuard) {
        return "wrote past a capacity of " + std::to_string(capacity) +
               " bytes";
      }
    }
  }
  return "";
}

} // namespace serializer_checks

#endif
