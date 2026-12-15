/* Publisher::publish() takes a message's size from calcTotalSize(): up to
 * 100 bytes it serializes into a 100-byte inline buffer, above that into a
 * buffer of exactly that size. Headers made by mros2_header_generator must
 * therefore report the size copyToBuf() writes. The fixtures
 * (tests/msg_fixtures) are generated before this test is built:
 *   SizeFixture:   every primitive alignment, a string, unbounded arrays of
 *                  int16, float64 and string, a bounded uint16 array
 *   NestedFixture: a SizeFixture and an array of SizeFixture
 *   KindsFixture:  every other field kind (int8, int64, uint64, uint8[],
 *                  bool[], float32[4], float64[2], header, an array of a
 *                  nested type, uint64[]), each after a 1-byte field
 *   NamesFixture:  fields named like the locals of serializeRawTo() and the
 *                  decoders (offset, capacity, written, align, ...)
 * Each case also checks that nothing is written past calcTotalSize(), and
 * that serializeRawTo() writes the same bytes and refuses every smaller
 * buffer without writing past it. */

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
#include "serializer_checks.h"
#include "mros2_test_msgs/msg/kinds_fixture.hpp"
#include "mros2_test_msgs/msg/names_fixture.hpp"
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

using mros2_test_msgs::msg::KindsFixture;
using mros2_test_msgs::msg::NamesFixture;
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

// Serializes into a guarded buffer and checks that every byte from
// reported on still holds the guard, whatever copyToBuf() counted.
template <class T>
bool untouchedBeyond(T &message, uint32_t reported)
{
  std::vector<uint8_t> buffer(8192, kGuard);
  message.copyToBuf(buffer.data() + 4);
  message.memAlign(buffer.data() + 4);
  message.getTotalSize();
  for (std::size_t i = reported; i < buffer.size(); ++i) {
    if (buffer[i] != kGuard) {
      return false;
    }
  }
  return true;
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
  check(untouchedBeyond(message, reported),
        name + ": nothing written past " + std::to_string(reported) +
            " bytes");
  const std::string problem =
      serializer_checks::boundedSerializerProblem(message);
  check(problem.empty(), name + ": serializeRawTo() writes the same bytes "
                                "and refuses every smaller buffer" +
                             (problem.empty() ? "" : " (" + problem + ")"));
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

// Every field kind the generator knows, each after a 1-byte field so that
// the padding before it changes with the lengths of the earlier sequences.
KindsFixture makeKinds(std::size_t bytes, std::size_t frame, std::size_t longs)
{
  KindsFixture message;
  message.a = -1;
  message.big = 0x0102030405060708ULL;
  message.bytes.assign(bytes, 0x11);
  message.b = 2;
  message.signed_big = -3;
  message.flags.assign((bytes + 3) % 6, 1);
  message.c = 4;
  message.quad = {{1.0f, 2.0f, 3.0f, 4.0f}};
  message.d = 5;
  message.pair = {{0.5, 0.25}};
  message.sec = 6;
  message.nanosec = 7;
  message.frame_id = std::string(frame, 'f');
  message.e = -8;
  message.labels.resize(2);
  message.labels[0].label = std::string(frame % 3, 'x');
  message.labels[0].names = {"", std::string(bytes, 'y')};
  message.labels[1].label = "z";
  message.f = 9;
  for (std::size_t i = 0; i < longs; ++i) {
    message.longs.push_back(i * 1000003ULL);
  }
  return message;
}

bool sameKinds(const KindsFixture &x, const KindsFixture &y)
{
  return x.a == y.a && x.big == y.big && x.bytes == y.bytes && x.b == y.b &&
         x.signed_big == y.signed_big && x.flags == y.flags && x.c == y.c &&
         x.quad == y.quad && x.d == y.d && x.pair == y.pair &&
         x.sec == y.sec && x.nanosec == y.nanosec &&
         x.frame_id == y.frame_id && x.e == y.e &&
         x.labels.size() == 2 && y.labels.size() == 2 &&
         x.labels[0].label == y.labels[0].label &&
         x.labels[0].names == y.labels[0].names &&
         x.labels[1].label == y.labels[1].label &&
         x.labels[1].names == y.labels[1].names && x.f == y.f &&
         x.longs == y.longs;
}

void testKinds()
{
  int sizeMismatch = 0;
  int overrun = 0;
  int decodeFailed = 0;
  int boundedFailed = 0;
  int cases = 0;
  bool sawLarge = false;
  for (std::size_t bytes = 0; bytes < 8; ++bytes) {
    for (std::size_t frame = 0; frame < 8; ++frame) {
      for (std::size_t longs = 0; longs < 3; ++longs) {
        KindsFixture message = makeKinds(bytes, frame, longs);
        const uint32_t reported = message.calcTotalSize();
        const std::vector<uint8_t> written = serializeInline(message);
        sizeMismatch += written.size() != reported ? 1 : 0;
        overrun += untouchedBeyond(message, reported) ? 0 : 1;
        KindsFixture received;
        decodeFailed += received.copyFromBuf(written.data() + 4,
                                             written.size() - 4) &&
                                sameKinds(received, message)
                            ? 0
                            : 1;
        boundedFailed +=
            serializer_checks::boundedSerializerProblem(message).empty() ? 0
                                                                          : 1;
        sawLarge = sawLarge || reported > kInlineBufferSize;
        ++cases;
      }
    }
  }
  check(sizeMismatch == 0,
        "KindsFixture: calcTotalSize() = bytes written in all " +
            std::to_string(cases) + " cases");
  check(overrun == 0, "KindsFixture: nothing written past calcTotalSize()");
  check(decodeFailed == 0, "KindsFixture: every case decodes intact");
  check(boundedFailed == 0,
        "KindsFixture: serializeRawTo() writes the same bytes and refuses "
        "every smaller buffer in every case");
  check(sawLarge, "KindsFixture: the cases include samples above 100 bytes");

  // The same message object published again, as publish() does each time.
  KindsFixture again = makeKinds(5, 3, 2);
  const std::vector<uint8_t> first = serializeInline(again);
  // 16 more bytes: more than the padding before a later field can absorb.
  again.bytes.insert(again.bytes.end(), 16, 0x22);
  const uint32_t reported = again.calcTotalSize();
  check(serializeInline(again).size() == reported && first.size() != reported,
        "KindsFixture: a changed message reuses the object with its new size");
}

// Fields named like the locals and parameters of serializeRawTo() and the
// decoders. Each must still carry its own value.
void testNames()
{
  NamesFixture message;
  message.a = 1;
  message.offset = 0x11111111;
  message.b = 2;
  message.capacity = 0x22222222;
  message.written = 0x33333333;
  message.align = 4;
  message.put = 5;
  message.padding = 0x6666;
  message.value = "value";
  message.text = "text!";
  message.element = {7, 8, 9};
  message.length = 0x0101010101010101ULL;
  message.c = 10;
  message.source.label = "source";
  message.source.names = {"n1", "n22"};
  message.boundary = 0x44444444;
  message.size = "size field";
  message.bytes = 0x77777777;
  checkReportedSize(message, "NamesFixture");

  std::vector<uint8_t> bounded(message.calcTotalSize(), 0);
  bounded[1] = 1;
  const mros2::SerializedBody body = mros2::serializeBody(
      message, bounded.data() + 4, message.calcTotalSize() - 4);
  NamesFixture received;
  check(body.fit &&
            received.copyFromBuf(bounded.data() + 4, body.written) &&
            received.offset == message.offset &&
            received.capacity == message.capacity &&
            received.written == message.written &&
            received.align == message.align && received.put == message.put &&
            received.padding == message.padding &&
            received.value == message.value && received.text == message.text &&
            received.element == message.element &&
            received.length == message.length &&
            received.source.label == message.source.label &&
            received.source.names == message.source.names &&
            received.boundary == message.boundary &&
            received.size == message.size && received.bytes == message.bytes,
        "NamesFixture: serializeRawTo() writes each field's own value");
}

} // namespace

int main()
{
  testSizeFixture();
  testThreshold();
  testNested();
  testKinds();
  testNames();
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
