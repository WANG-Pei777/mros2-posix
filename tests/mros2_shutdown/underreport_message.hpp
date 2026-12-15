/* A header with serializeRawTo() whose calcTotalSize() disagrees with what
 * it writes, as after a hand edit. reportedSize is what calcTotalSize()
 * returns, payload is what serializeRawTo() writes. serializeRawTo() records
 * the capacity publish() gives it and, like a generated one, never writes
 * past it, so the test can check that publish() passes the room the buffer
 * really has and publishes nothing. */
#ifndef TEST_UNDERREPORT_MESSAGE_HPP
#define TEST_UNDERREPORT_MESSAGE_HPP

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace test_msgs
{
namespace msg
{
class Underreport
{
public:
  static uint32_t capacitySeen;

  uint32_t cntPub = 0;
  uint32_t reportedSize = 0;
  std::vector<uint8_t> payload;

  bool serializeRawTo(uint8_t *addrPtr, uint32_t capacity,
                      uint32_t &written) const
  {
    capacitySeen = capacity;
    if (payload.size() > capacity)
    {
      return false;
    }
    if (!payload.empty())
    {
      std::memcpy(addrPtr, payload.data(), payload.size());
    }
    written = static_cast<uint32_t>(payload.size());
    return true;
  }

  // Not used when serializeRawTo() exists; present as in every header.
  uint32_t copyToBuf(uint8_t *)
  {
    return 0;
  }

  void memAlign(uint8_t *) {}

  uint32_t getTotalSize()
  {
    const uint32_t total = cntPub;
    cntPub = 0;
    return total;
  }

  uint32_t calcRawTotalSize() { return reportedSize - 4; }

  uint32_t calcTotalSize() { return reportedSize; }
};
} // namespace msg
} // namespace test_msgs

namespace message_traits
{
template <>
struct TypeName<test_msgs::msg::Underreport *>
{
  static const char *value() { return "test_msgs::msg::dds_::Underreport_"; }
};
} // namespace message_traits

#endif
