/* A message header with a real calcTotalSize() but no serializeRawTo(), as
 * written by hand or by a generator before v0.6.0 with sizes. Its
 * copyToBuf() cannot be bounded, so publish() must not call it.
 * copyToBuf() counts its calls. */
#ifndef TEST_UNBOUNDED_MESSAGE_HPP
#define TEST_UNBOUNDED_MESSAGE_HPP

#include <cstdint>
#include <cstring>
#include <string>

namespace test_msgs
{
namespace msg
{
class Unbounded
{
public:
  static int copyCalls;

  uint32_t cntPub = 0;
  uint8_t payload[60] = {};

  uint32_t copyToBuf(uint8_t *addrPtr)
  {
    ++copyCalls;
    std::memcpy(addrPtr, payload, sizeof(payload));
    cntPub += sizeof(payload);
    return cntPub;
  }

  void memAlign(uint8_t *) {}

  uint32_t getTotalSize()
  {
    const uint32_t total = cntPub;
    cntPub = 0;
    return total;
  }

  uint32_t calcRawTotalSize() { return sizeof(payload); }

  uint32_t calcTotalSize() { return 4 + sizeof(payload); }
};
} // namespace msg
} // namespace test_msgs

namespace message_traits
{
template <>
struct TypeName<test_msgs::msg::Unbounded *>
{
  static const char *value() { return "test_msgs::msg::dds_::Unbounded_"; }
};
} // namespace message_traits

#endif
