/* A generated message (LiarOuter) whose nested field's header
 * (liar_stubs/.../liar_inner.hpp) reports more bytes than the room it was
 * given. The generated serializeRawTo() must refuse the sample instead of
 * moving past the end of the buffer, and write nothing after the buffer. */

#include <cstdint>
#include <cstdio>
#include <vector>

namespace message_traits
{
template <class T>
struct TypeName
{
  static const char *value();
};
} // namespace message_traits

#include "mros2/serialized_sample.h"
#include "mros2_test_msgs/msg/liar_outer.hpp"

int main()
{
  constexpr uint8_t kGuard = 0xA5;
  int failed = 0;
  int total = 0;
  for (uint32_t capacity = 0; capacity < 64; ++capacity) {
    mros2_test_msgs::msg::LiarOuter message;
    message.a = 1;
    message.tail = 0x01020304;
    std::vector<uint8_t> buffer(capacity + 256, kGuard);
    uint32_t written = 0;
    const bool accepted = message.serializeRawTo(buffer.data(), capacity, written);
    bool untouched = true;
    for (std::size_t i = capacity; i < buffer.size(); ++i) {
      untouched = untouched && buffer[i] == kGuard;
    }
    ++total;
    if (accepted || !untouched) {
      ++failed;
      std::printf("[FAIL] capacity %u: accepted=%d untouched=%d\n", capacity,
                  accepted, untouched);
    }
  }
  std::printf("[%s] a nested header that over-reports its bytes is refused "
              "for every capacity 0-63, nothing written past the buffer\n",
              failed == 0 ? "PASS" : "FAIL");
  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
