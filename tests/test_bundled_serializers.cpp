/* Every message header bundled with mros2 (mros2_msgs) has serializeRawTo(),
 * which publish() uses instead of copyToBuf(). For each header and a range
 * of values, it must write exactly the bytes copyToBuf() writes, and refuse
 * any smaller buffer without writing past it (support/serializer_checks.h). */

#include <cstdint>
#include <cstdio>
#include <string>

namespace message_traits
{
template <class T>
struct TypeName
{
  static const char *value();
};
} // namespace message_traits

#include "geometry_msgs/msg/pose.hpp"
#include "geometry_msgs/msg/twist.hpp"
#include "sensor_msgs/msg/image.hpp"
#include "std_msgs/msg/bool.hpp"
#include "std_msgs/msg/byte.hpp"
#include "std_msgs/msg/char.hpp"
#include "std_msgs/msg/float32.hpp"
#include "std_msgs/msg/float64.hpp"
#include "std_msgs/msg/header.hpp"
#include "std_msgs/msg/int16.hpp"
#include "std_msgs/msg/int32.hpp"
#include "std_msgs/msg/int64.hpp"
#include "std_msgs/msg/int8.hpp"
#include "std_msgs/msg/string.hpp"
#include "std_msgs/msg/u_int16.hpp"
#include "std_msgs/msg/u_int32.hpp"
#include "std_msgs/msg/u_int64.hpp"
#include "std_msgs/msg/u_int8.hpp"

#include "serializer_checks.h"

namespace
{

int total = 0;
int failed = 0;

template <class T>
void check(const T &message, const std::string &name)
{
  const std::string problem =
      serializer_checks::boundedSerializerProblem(message);
  ++total;
  if (!problem.empty()) {
    ++failed;
  }
  std::printf("[%s] %s%s%s\n", problem.empty() ? "PASS" : "FAIL",
              name.c_str(), problem.empty() ? "" : ": ", problem.c_str());
}

template <class T, class V>
void checkScalar(V value, const std::string &name)
{
  T message;
  message.data = value;
  check(message, name);
}

} // namespace

int main()
{
  checkScalar<std_msgs::msg::Bool>(1, "std_msgs/Bool");
  checkScalar<std_msgs::msg::Byte>(0x7f, "std_msgs/Byte");
  checkScalar<std_msgs::msg::Char>('c', "std_msgs/Char");
  checkScalar<std_msgs::msg::Int8>(-8, "std_msgs/Int8");
  checkScalar<std_msgs::msg::UInt8>(200, "std_msgs/UInt8");
  checkScalar<std_msgs::msg::Int16>(-1600, "std_msgs/Int16");
  checkScalar<std_msgs::msg::UInt16>(60000, "std_msgs/UInt16");
  checkScalar<std_msgs::msg::Int32>(-320000, "std_msgs/Int32");
  checkScalar<std_msgs::msg::UInt32>(4000000000U, "std_msgs/UInt32");
  checkScalar<std_msgs::msg::Float32>(1.5f, "std_msgs/Float32");
  checkScalar<std_msgs::msg::Int64>(-6400000000LL, "std_msgs/Int64");
  checkScalar<std_msgs::msg::UInt64>(18000000000000000000ULL,
                                     "std_msgs/UInt64");
  checkScalar<std_msgs::msg::Float64>(2.25, "std_msgs/Float64");

  for (std::size_t length : {0, 1, 2, 3, 4, 5, 91, 92, 200}) {
    std_msgs::msg::String text;
    text.data = std::string(length, 's');
    check(text, "std_msgs/String length " + std::to_string(length));

    std_msgs::msg::Header header;
    header.sec = -1;
    header.nanosec = 2;
    header.frame_id = std::string(length, 'h');
    check(header, "std_msgs/Header frame_id length " + std::to_string(length));
  }

  geometry_msgs::msg::Pose pose;
  pose.position.x = 1.5;
  pose.position.y = -2.25;
  pose.position.z = 3.0;
  pose.orientation.x = 0.125;
  pose.orientation.y = 0.25;
  pose.orientation.z = 0.5;
  pose.orientation.w = 0.75;
  check(pose, "geometry_msgs/Pose");

  geometry_msgs::msg::Twist twist;
  twist.linear.x = 1;
  twist.linear.y = 2;
  twist.linear.z = 3;
  twist.angular.x = 4;
  twist.angular.y = 5;
  twist.angular.z = 6;
  check(twist, "geometry_msgs/Twist");

  for (std::size_t frame : {0, 1, 3}) {
    for (std::size_t encoding : {0, 2, 4}) {
      for (std::size_t bytes : {0, 1, 7, 300}) {
        sensor_msgs::msg::Image image;
        image.sec = 1;
        image.nanosec = 2;
        image.frame_id = std::string(frame, 'f');
        image.height = 3;
        image.width = 4;
        image.encoding = std::string(encoding, 'e');
        image.is_bigendian = 1;
        image.step = 5;
        image.data.assign(bytes, 0x42);
        check(image, "sensor_msgs/Image frame " + std::to_string(frame) +
                         " encoding " + std::to_string(encoding) + " data " +
                         std::to_string(bytes));
      }
    }
  }

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
