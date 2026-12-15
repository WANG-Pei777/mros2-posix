/* A message header as mros2_header_generator wrote it before v0.6.0: its
 * calcRawTotalSize() returns 0, so calcTotalSize() reports 4 bytes whatever
 * the message holds. This one writes 200 bytes, more than the 100-byte
 * inline buffer of publish(). copyToBuf() counts its calls, so the test can
 * check that publish() writes nothing. */
#ifndef TEST_LEGACY_MESSAGE_HPP
#define TEST_LEGACY_MESSAGE_HPP

#include <cstdint>
#include <cstring>
#include <string>

namespace test_msgs
{
namespace msg
{
class LegacyMessage
{
public:
  static int copyCalls;

  uint8_t payload[200] = {};
  uint32_t cntPub = 0;

  void copyToBuf(uint8_t *addrPtr)
  {
    ++copyCalls;
    std::memcpy(addrPtr, payload, sizeof(payload));
    cntPub += sizeof(payload);
  }

  void memAlign(uint8_t *) {}

  uint32_t getTotalSize() { return cntPub; }

  uint32_t calcRawTotalSize() { return 0; }

  uint32_t calcTotalSize()
  {
    uint32_t tmp = 4 + calcRawTotalSize();
    tmp += (0 == (tmp % 4) ? 0 : (4 - (tmp % 4)));
    return tmp;
  }
};
} // namespace msg
} // namespace test_msgs

namespace message_traits
{
template <>
struct TypeName<test_msgs::msg::LegacyMessage *>
{
  static const char *value() { return "test_msgs::msg::dds_::LegacyMessage_"; }
};
} // namespace message_traits

#endif
