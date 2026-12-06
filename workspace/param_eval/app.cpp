/* ROS 2 parameters on mros2, agent-free.
 *
 * Node "mros2_param" declares a fixed set of parameters (every type, a range,
 * a read-only one, arrays) plus PARAM_EVAL_EXTRA integers, serves them, and
 * echoes std_msgs/String "rt/param_ping" -> "rt/param_pong" so that the same
 * node also has ordinary endpoints in its graph entry.
 *
 * Console lines (key=value after the tag):
 *   PMEM  stage=<boot|node|declared|started|ready> rss_kb heap_used  memory per stage
 *   PSET  name=... type=...                                          accepted change
 *   PSTAT per-op calls and handler time, sets, events, rss_kb, heap_used
 *
 * generator hint: create_publisher<std_msgs::msg::String> create_subscription<std_msgs::msg::String>
 */
#include "mros2.h"
#include "mros2/parameters.h"
#include "std_msgs/msg/string.hpp"

#include "cmsis_os.h"
#include "mros2-platform.h"

#include <malloc.h>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

mros2::Publisher pong;

long rss_kb()
{
  long pages = 0, resident = 0;
  FILE *f = std::fopen("/proc/self/statm", "r");
  if (f != nullptr) {
    if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
    std::fclose(f);
  }
  return resident * 4;
}

size_t heap_used()
{
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
  struct mallinfo2 m = mallinfo2();
  return m.uordblks + m.hblkhd;
#else
  struct mallinfo m = mallinfo();
  return static_cast<size_t>(m.uordblks) + static_cast<size_t>(m.hblkhd);
#endif
}

void pmem(const char *stage)
{
  std::printf("PMEM stage=%s rss_kb=%ld heap_used=%zu\n", stage, rss_kb(), heap_used());
  std::fflush(stdout);
}

void on_ping(std_msgs::msg::String *msg)
{
  pong.publish(*msg);
}

#if PARAM_EVAL_ENABLE
bool on_set(const mros2::Parameter &p, std::string &reason)
{
  if (p.name == "mode" && p.value.string_value == "forbidden") {
    reason = "mode 'forbidden' is rejected by the application";
    return false;
  }
  std::printf("PSET name=%s type=%s\n", p.name.c_str(),
              rcl_interfaces::msg::typeName(p.value.type));
  std::fflush(stdout);
  return true;
}
#endif

#if PARAM_EVAL_ENABLE
void declare_all()
{
  using mros2::ParameterServer;
  using mros2::param_value;
  mros2::ParameterDescriptor d;

  d = {};
  d.description = "publish rate";
  d.integer_range.push_back({1, 1000, 1});
  ParameterServer::declare("rate_hz", param_value(int64_t{50}), d);

  d = {};
  d.description = "controller gain";
  d.floating_point_range.push_back({0.0, 10.0, 0.0});
  ParameterServer::declare("gain", param_value(1.5), d);

  ParameterServer::declare("enabled", param_value(true));
  ParameterServer::declare("mode", param_value("auto"));

  d = {};
  d.read_only = true;
  d.description = "firmware version";
  ParameterServer::declare("version", param_value("mros2-posix-f"), d);

  ParameterServer::declare("qos.depth", param_value(int64_t{10}));
  ParameterServer::declare("qos.reliable", param_value(true));
  ParameterServer::declare("qos.deadline.ms", param_value(int64_t{100}));

  ParameterServer::declare("ids", param_value(std::vector<int64_t>{1, 2, 3}));
  ParameterServer::declare("weights", param_value(std::vector<double>{0.25, 0.5}));
  ParameterServer::declare("topics", param_value(std::vector<std::string>{"a", "bb"}));
  ParameterServer::declare("flags", param_value(std::vector<bool>{true, false, true}));
  ParameterServer::declare("blob", param_value(std::vector<uint8_t>{0xde, 0xad}));

  d = {};
  d.dynamic_typing = true;
  ParameterServer::declare("anything", param_value(int64_t{0}), d);

  char name[32];
  for (unsigned i = 0; i < PARAM_EVAL_EXTRA; ++i) {
    std::snprintf(name, sizeof(name), "extra.p%03u", i);
    ParameterServer::declare(name, param_value(static_cast<int64_t>(i)));
  }
  ParameterServer::on_set(on_set);
}
#endif

#if PARAM_EVAL_ENABLE
void print_stats()
{
  static const char *const ops[] = {"list", "get", "set", "types", "describe", "atomic"};
  const mros2::ParameterServer::Stats s = mros2::ParameterServer::stats();
  std::printf("PSTAT n=%zu", mros2::ParameterServer::size());
  for (int i = 0; i < mros2::ParameterServer::NUM_OPS; ++i) {
    const uint64_t mean = s.calls[i] ? s.handler_us_sum[i] / s.calls[i] : 0;
    std::printf(" %s=%" PRIu32 "/%" PRIu64 "/%" PRIu32, ops[i], s.calls[i], mean,
                s.handler_us_max[i]);
  }
  std::printf(" sets_ok=%" PRIu32 " sets_rej=%" PRIu32 " ev=%" PRIu32 "/%" PRIu32
              " rss_kb=%ld heap_used=%zu\n",
              s.sets_accepted, s.sets_rejected, s.events_published, s.events_failed,
              rss_kb(), heap_used());
  std::fflush(stdout);
}
#endif

} // namespace

int main(int argc, char *argv[])
{
  (void)argc; (void)argv;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  pmem("boot");
  if (!mros2_platform_network_connect()) {
    std::printf("failed to set up the network I/F\n");
    return 1;
  }
  std::printf("PBOOT ip=%s full=%d events=%d graph=%d extra=%d enable=%d max_params=%d\n",
              NETIF_IPADDR, MROS2_PARAM_FULL, MROS2_PARAM_EVENTS, MROS2_GRAPH_INFO,
              PARAM_EVAL_EXTRA, PARAM_EVAL_ENABLE, MROS2_PARAM_MAX_PARAMETERS);
  mros2::init(0, NULL);
  mros2::Node node = mros2::Node::create_node("mros2_param");
  pmem("node");
#if PARAM_EVAL_ENABLE
  declare_all();
  pmem("declared");
  mros2::ParameterServer::start(node);
  pmem("started");
#endif
  pong = node.create_publisher<std_msgs::msg::String>("param_pong", mros2::QoSProfile::reliable());
  mros2::Subscriber sub =
      node.create_subscription<std_msgs::msg::String>("param_ping", mros2::QoSProfile::reliable(), on_ping);
  (void)sub;
#if PARAM_EVAL_ENABLE
  mros2::announce_node_graph(node);
#endif
  osDelay(100);
  pmem("ready");
  for (;;) {
    osDelay(PARAM_EVAL_STAT_S * 1000);
#if PARAM_EVAL_ENABLE
    print_stats();
#else
    pmem("idle");
#endif
  }
  return 0;
}
