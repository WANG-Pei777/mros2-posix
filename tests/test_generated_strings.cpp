/* Strings in headers made by mros2_header_generator. In CDR the length of a
 * string counts its terminating NUL; the application std::string omits it.
 * The fixture message (tests/msg_fixtures) is generated before this test is
 * built:
 *   string label
 *   string[] names
 * The expected bytes are the standard little-endian CDR body that a ROS 2
 * peer sends for the same values. */

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace message_traits
{
template <class T>
struct TypeName
{
  static const char *value();
};
} // namespace message_traits

#include "mros2_test_msgs/msg/string_fixture.hpp"

namespace
{

int total = 0;
int failed = 0;

void check(bool condition, const char *label)
{
  ++total;
  if (!condition) {
    ++failed;
  }
  std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
}

using Fixture = mros2_test_msgs::msg::StringFixture;

// label "abc", names ["", "xy"]
const std::vector<uint8_t> kNonEmpty = {
    4, 0, 0, 0, 'a', 'b', 'c', 0, // label: length 4 = "abc" + NUL
    2, 0, 0, 0,                   // names: 2 elements
    1, 0, 0, 0, 0,                // "": length 1 = NUL only
    0, 0, 0,                      // alignment of the next length
    3, 0, 0, 0, 'x', 'y', 0,      // "xy"
};

// label "", names []
const std::vector<uint8_t> kEmpty = {
    1, 0, 0, 0, 0, // label: length 1 = NUL only
    0, 0, 0,       // alignment
    0, 0, 0, 0,    // names: 0 elements
};

bool encodesTo(Fixture message, const std::vector<uint8_t> &expected)
{
  std::vector<uint8_t> buffer(256, 0xAA);
  message.copyToBuf(buffer.data());
  const uint32_t written = message.getTotalSize();
  return written >= expected.size() &&
         std::memcmp(buffer.data(), expected.data(), expected.size()) == 0;
}

void testEncoder()
{
  Fixture message;
  message.label = "abc";
  message.names = {"", "xy"};
  check(encodesTo(message, kNonEmpty),
        "encoder: nonempty string and string sequence match CDR");

  Fixture empty;
  empty.label = "";
  check(encodesTo(empty, kEmpty), "encoder: empty string matches CDR");
}

void testBoundedDecoder()
{
  Fixture message;
  check(message.copyFromBuf(kNonEmpty.data(),
                            static_cast<uint32_t>(kNonEmpty.size())) &&
            message.label == "abc" && message.names.size() == 2 &&
            message.names[0].empty() && message.names[1] == "xy",
        "bounded decoder: strings come without the terminating NUL");

  Fixture empty;
  empty.label = "stale";
  check(empty.copyFromBuf(kEmpty.data(),
                          static_cast<uint32_t>(kEmpty.size())) &&
            empty.label.empty() && empty.names.empty(),
        "bounded decoder: empty string has length 0");
}

void testLegacyDecoder()
{
  Fixture message;
  message.copyFromBuf(kNonEmpty.data());
  check(message.label == "abc" && message.names.size() == 2 &&
            message.names[0].empty() && message.names[1] == "xy",
        "legacy decoder: strings come without the terminating NUL");
}

void testRoundTrip()
{
  Fixture sent;
  sent.label = "frame";
  sent.names = {"a", "", "longer name"};
  std::vector<uint8_t> buffer(256, 0);
  sent.copyToBuf(buffer.data());
  const uint32_t size = sent.getTotalSize();
  Fixture received;
  check(received.copyFromBuf(buffer.data(), size) &&
            received.label == sent.label && received.names == sent.names,
        "round trip keeps every string");
}

} // namespace

int main()
{
  testEncoder();
  testBoundedDecoder();
  testLegacyDecoder();
  testRoundTrip();
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
