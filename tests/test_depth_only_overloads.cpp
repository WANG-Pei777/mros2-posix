/* create_publisher<T>("topic", depth) and create_subscription<T>("topic",
 * depth, cb) must compile, link, and forward the depth as a QoSProfile. The
 * QoSProfile overloads live in mros2.cpp; they are replaced here by recorders. */

#include "mros2.h"

#include <cstdio>

namespace {

struct Msg {};

int total = 0;
int failed = 0;
int calls = 0;
int last_depth = -1;

void check(bool condition, const char *label) {
  ++total;
  if (!condition) {
    ++failed;
  }
  std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
}

void callback(Msg *) {}

}  // namespace

namespace mros2 {

template <class T>
Publisher Node::create_publisher(const std::string &, const QoSProfile &qos) {
  ++calls;
  last_depth = static_cast<int>(qos.depth);
  return Publisher();
}

template <class T>
Subscriber Node::create_subscription(const std::string &, const QoSProfile &qos,
                                     void (*)(T *)) {
  ++calls;
  last_depth = static_cast<int>(qos.depth);
  return Subscriber();
}

}  // namespace mros2

int main() {
  mros2::Node node;

  node.create_publisher<Msg>("to_linux", 10);
  check(calls == 1 && last_depth == 10, "publisher depth-only call forwards depth 10");

  node.create_subscription<Msg>("to_stm", 7, callback);
  check(calls == 2 && last_depth == 7, "subscription depth-only call forwards depth 7");

  const mros2::QoSProfile from_depth(3);
  check(from_depth.reliability == rtps::ReliabilityKind_t::RELIABLE &&
            from_depth.durability == rtps::DurabilityKind_t::VOLATILE,
        "depth-only profile keeps Reliable and Volatile defaults");

  std::printf("Depth-only overloads: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
