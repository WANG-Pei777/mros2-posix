/* Subscriptions pick the bounded decoder copyFromBuf(data, size) when a
 * message type has one and the legacy copyFromBuf(data) otherwise. Only the
 * selected call may be instantiated: sensor_msgs::msg::Image has only the
 * bounded decoder, and a header made by an older generator has only the
 * legacy one. This file compiles both, and checks that every bundled
 * primitive type rejects an incomplete payload. Built as C++14. */

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace message_traits
{
template <class T>
struct TypeName
{
  static const char *value();
};
} // namespace message_traits

#include "mros2/message_decode.h"
#include "sensor_msgs/msg/image.hpp"
#include "std_msgs/msg/bool.hpp"
#include "std_msgs/msg/byte.hpp"
#include "std_msgs/msg/char.hpp"
#include "std_msgs/msg/float32.hpp"
#include "std_msgs/msg/float64.hpp"
#include "std_msgs/msg/int16.hpp"
#include "std_msgs/msg/int32.hpp"
#include "std_msgs/msg/int64.hpp"
#include "std_msgs/msg/int8.hpp"
#include "std_msgs/msg/string.hpp"
#include "std_msgs/msg/u_int16.hpp"
#include "std_msgs/msg/u_int32.hpp"
#include "std_msgs/msg/u_int64.hpp"
#include "std_msgs/msg/u_int8.hpp"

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

// A message header from before bounded decoding: only the legacy decoder,
// and no validator.
class LegacyMessage
{
public:
  int32_t value = 0;
  void copyFromBuf(const uint8_t *addrPtr) { std::memcpy(&value, addrPtr, 4); }
};

static_assert(mros2::HasBoundedCopyFromBuf<sensor_msgs::msg::Image>::value,
              "Image uses the bounded decoder");
static_assert(!mros2::HasBoundedCopyFromBuf<LegacyMessage>::value,
              "a legacy header uses the legacy decoder");
static_assert(!mros2::HasBoundedValidateFromBuf<LegacyMessage>::value,
              "a legacy header has no validator");
static_assert(mros2::HasBoundedCopyFromBuf<std_msgs::msg::Int32>::value &&
                  mros2::HasBoundedValidateFromBuf<std_msgs::msg::Int32>::value,
              "bundled primitives use the bounded decoder");

void testImageSubscriptionPath()
{
  // Instantiates the same calls as Subscriber::payload_validator and
  // Subscriber::callback_handler for an Image subscription.
  const uint8_t empty[4] = {0, 0, 0, 0};
  sensor_msgs::msg::Image image;
  const bool valid = mros2::validateMessageBuffer<sensor_msgs::msg::Image>(
      empty, sizeof(empty),
      mros2::HasBoundedValidateFromBuf<sensor_msgs::msg::Image>());
  const bool decoded =
      mros2::copyMessageFromBoundedBuffer(image, empty, sizeof(empty));
  check(!valid && !decoded, "Image: a 4-byte payload is rejected");
}

void testLegacySubscriptionPath()
{
  const int32_t sent = 1234;
  uint8_t payload[4];
  std::memcpy(payload, &sent, sizeof(sent));
  LegacyMessage message;
  const bool valid = mros2::validateMessageBuffer<LegacyMessage>(
      payload, sizeof(payload),
      mros2::HasBoundedValidateFromBuf<LegacyMessage>());
  const bool decoded =
      mros2::copyMessageFromBoundedBuffer(message, payload, sizeof(payload));
  check(valid && decoded && message.value == sent,
        "legacy header: decoded with copyFromBuf(data)");
}

// Every payload shorter than the value is rejected by the Reader's payload
// check and by the decoder, which leaves the message unchanged. The complete
// payload is decoded. The bytes are 1, 2, ...: a valid bool and a finite
// float.
template <class Message>
void testPrimitiveRejectsIncompletePayload(const char *name)
{
  Message original;
  std::memset(&original.data, 0, sizeof(original.data));
  uint8_t payload[sizeof(original.data)];
  for (uint32_t i = 0; i < sizeof(payload); ++i) {
    payload[i] = static_cast<uint8_t>(i + 1);
  }

  bool rejected = true;
  for (uint32_t size = 0; size < sizeof(payload); ++size) {
    Message message = original;
    // The Reader checks the serialized payload: encapsulation header first.
    uint8_t serialized[4 + sizeof(payload)] = {0, 1, 0, 0};
    std::memcpy(serialized + 4, payload, size);
    const bool valid =
        mros2::validateSerializedPayload<Message>(serialized, 4 + size);
    const bool decoded =
        mros2::copyMessageFromBoundedBuffer(message, payload, size);
    rejected = rejected && !valid && !decoded &&
               std::memcmp(&message.data, &original.data,
                           sizeof(message.data)) == 0;
  }
  char label[96];
  std::snprintf(label, sizeof(label),
                "%s: every payload shorter than %u bytes is rejected", name,
                static_cast<unsigned>(sizeof(payload)));
  check(rejected, label);

  Message message = original;
  const bool decoded =
      mros2::validateMessageBuffer<Message>(
          payload, sizeof(payload),
          mros2::HasBoundedValidateFromBuf<Message>()) &&
      mros2::copyMessageFromBoundedBuffer(message, payload, sizeof(payload)) &&
      std::memcmp(&message.data, payload, sizeof(payload)) == 0;
  std::snprintf(label, sizeof(label), "%s: a complete payload is decoded", name);
  check(decoded, label);
}

void testPrimitivesRejectIncompletePayload()
{
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Bool>("Bool");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Byte>("Byte");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Char>("Char");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Float32>("Float32");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Float64>("Float64");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Int8>("Int8");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Int16>("Int16");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Int32>("Int32");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::Int64>("Int64");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::UInt8>("UInt8");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::UInt16>("UInt16");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::UInt32>("UInt32");
  testPrimitiveRejectsIncompletePayload<std_msgs::msg::UInt64>("UInt64");
}

void testStringDropsTerminator()
{
  // CDR string "hi": length 3 including the terminating NUL.
  const uint8_t payload[] = {3, 0, 0, 0, 'h', 'i', 0};
  std_msgs::msg::String message;
  check(mros2::copyMessageFromBoundedBuffer(message, payload, sizeof(payload)) &&
            message.data == "hi",
        "String: decoded without the terminating NUL");
}

} // namespace

int main()
{
  testImageSubscriptionPath();
  testLegacySubscriptionPath();
  testPrimitivesRejectIncompletePayload();
  testStringDropsTerminator();
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
