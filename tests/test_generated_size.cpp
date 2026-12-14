/* Publisher::publish() takes a message's size from calcTotalSize(): up to
 * 100 bytes it serializes into a 100-byte inline buffer, above that into a
 * buffer of exactly that size. Headers made by mros2_header_generator must
 * therefore report the size copyToBuf() writes. The fixtures
 * (tests/msg_fixtures) are generated before this test is built:
 *   SizeFixture:   every primitive alignment, a string, unbounded arrays of
 *                  int16, float64 and string, a bounded uint16 array
 *   NestedFixture: a SizeFixture and an array of SizeFixture */

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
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
#include "mros2_test_msgs/msg/nested_fixture.hpp"
#include "mros2_test_msgs/msg/size_fixture.hpp"

namespace
{

int total = 0;
int failed = 0;

void check(bool condition, const std::string &label)
{
  ++total;
  if (!condition) {
    ++failed;
  }
  std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label.c_str());
}

constexpr uint32_t kInlineBufferSize = 100; // Publisher::publish
constexpr uint8_t kGuard = 0xA5;

using mros2_test_msgs::msg::NestedFixture;
using mros2_test_msgs::msg::SizeFixture;

SizeFixture makeSize(std::size_t textLength, std::size_t elements)
{
  SizeFixture message;
  message.flag = 1;
  message.id = 0x01020304;
  message.text = std::string(textLength, 't');
  message.small = -2;
  message.value = 3.5;
  for (std::size_t i = 0; i < elements; ++i) {
    message.shorts.push_back(static_cast<int16_t>(i));
    message.doubles.push_back(static_cast<double>(i) / 4);
    message.names.push_back(std::string(i, 'n'));
  }
  message.triple = {{7, 8, 9}};
  message.done = 1;
  return message;
}

bool sameSize(const SizeFixture &a, const SizeFixture &b)
{
  return a.flag == b.flag && a.id == b.id && a.text == b.text &&
         a.small == b.small && a.value == b.value && a.shorts == b.shorts &&
         a.doubles == b.doubles && a.names == b.names && a.triple == b.triple &&
         a.done == b.done;
}

// Serializes as the inline path of publish() does, into a large guarded
// buffer, and returns the bytes written including the encapsulation header.
template <class T>
std::vector<uint8_t> serializeInline(T &message)
{
  std::vector<uint8_t> buffer(8192, kGuard);
  buffer[0] = 0;
  buffer[1] = 1;
  buffer[2] = 0;
  buffer[3] = 0;
  message.copyToBuf(buffer.data() + 4);
  message.memAlign(buffer.data() + 4);
  buffer.resize(message.getTotalSize() + 4);
  return buffer;
}

template <class T>
void checkReportedSize(T message, const std::string &name)
{
  const uint32_t reported = message.calcTotalSize();
  const std::vector<uint8_t> first = serializeInline(message);
  check(first.size() == reported,
        name + ": calcTotalSize() " + std::to_string(reported) +
            " = bytes written " + std::to_string(first.size()));
  const std::vector<uint8_t> second = serializeInline(message);
  check(second == first, name + ": serializing again gives the same bytes");
}

void testSizeFixture()
{
  checkReportedSize(makeSize(0, 0), "SizeFixture empty");
  for (std::size_t elements = 1; elements <= 5; ++elements) {
    checkReportedSize(makeSize(elements * 3 + 1, elements),
                      "SizeFixture " + std::to_string(elements) + " elements");
  }
}

void testThreshold()
{
  // Below: the inline buffer holds everything publish() writes.
  SizeFixture below = makeSize(10, 1);
  const uint32_t belowSize = below.calcTotalSize();
  check(belowSize <= kInlineBufferSize &&
            serializeInline(below).size() <= kInlineBufferSize,
        "below 100 bytes: " + std::to_string(belowSize) +
            " bytes, written within the inline buffer");

  // Above: a buffer of exactly calcTotalSize(), decoded back intact.
  SizeFixture above = makeSize(150, 3);
  const uint32_t aboveSize = above.calcTotalSize();
  check(aboveSize > kInlineBufferSize,
        "above 100 bytes: " + std::to_string(aboveSize) + " bytes reported");
  mros2::SerializedSample sample =
      mros2::SerializedSample::serialize(above, aboveSize);
  SizeFixture received;
  check(sample.valid() && sample.size() == aboveSize &&
            received.copyFromBuf(sample.data() + 4, sample.size() - 4) &&
            sameSize(received, above),
        "above 100 bytes: serialized into its own buffer and decoded intact");
}

void testNested()
{
  NestedFixture nested;
  nested.tag = 9;
  nested.inner = makeSize(5, 2);
  nested.items.push_back(makeSize(1, 1));
  nested.items.push_back(makeSize(30, 4));
  checkReportedSize(nested, "NestedFixture");
  check(nested.calcTotalSize() > kInlineBufferSize,
        "NestedFixture: larger than the inline buffer");

  mros2::SerializedSample sample =
      mros2::SerializedSample::serialize(nested, nested.calcTotalSize());
  NestedFixture received;
  check(sample.valid() &&
            received.copyFromBuf(sample.data() + 4, sample.size() - 4) &&
            received.tag == nested.tag && sameSize(received.inner, nested.inner) &&
            received.items.size() == 2 &&
            sameSize(received.items[0], nested.items[0]) &&
            sameSize(received.items[1], nested.items[1]),
        "NestedFixture: decoded intact");
}

} // namespace

int main()
{
  testSizeFixture();
  testThreshold();
  testNested();
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
