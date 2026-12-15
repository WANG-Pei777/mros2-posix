/* Replaces the generated liar_inner.hpp for test_nested_liar: a nested
 * header whose serializeRawTo() returns true but reports more bytes than the
 * room it was given, as a hand-written header that breaks the contract
 * might. It writes nothing. */
#ifndef TEST_LIAR_INNER_HPP
#define TEST_LIAR_INNER_HPP

#include <cstdint>

namespace mros2_test_msgs
{
namespace msg
{
class LiarInner
{
public:
  uint32_t cntPub = 0;
  uint32_t cntSub = 0;
  uint8_t x = 0;

  bool serializeRawTo(uint8_t *, uint32_t capacity, uint32_t &written) const
  {
    written = capacity + 100;
    return true;
  }
  uint32_t copyToBuf(uint8_t *) { return 0; }
  uint32_t copyFromBuf(const uint8_t *) { return 0; }
  bool copyFromBuf(const uint8_t *, uint32_t) { return false; }
  bool boundedSizeFromBuf(const uint8_t *, uint32_t, uint32_t &) const
  {
    return false;
  }
  uint32_t calcRawTotalSize() { return 1; }
};
} // namespace msg
} // namespace mros2_test_msgs

#endif
