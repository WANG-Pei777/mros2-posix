/*
 * boot_probe: where does reset-to-ready go? (RPi, mros2-posix)
 * Times are ms since process start (esp_timer starts at static init).
 * Console: BOOT_STAGE net_ms= init_ms= node_ms= endpoints_ms= pub_matched_ms=
 *          sub_matched_ms= ready_ms=   then COMPARE_MISSING (end marker)
 * Protocol = seven_qos_performance_pilot warm-up; host: echo_node --reliable.
 *
 * generator hint: create_publisher<std_msgs::msg::String> create_subscription
 */
// generator hint: create_subscription<std_msgs::msg::String>

#include "mros2.h"
#include "mros2-platform.h"
#include "std_msgs/msg/string.hpp"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {
std::atomic<int64_t> g_ready_us{-1};
mros2::Publisher g_pub;
mros2::Subscriber g_sub;
int64_t t_net, t_init, t_node, t_ep;

void on_reply(std_msgs::msg::String *m)
{
  if (m->data.size() > 1 && m->data[0] == 'W' && m->data[1] == ':') {
    int64_t expected = -1;
    g_ready_us.compare_exchange_strong(expected, esp_timer_get_time());
  }
}

int64_t ms(int64_t us) { return us < 0 ? -1 : us / 1000; }

void probe_task(void *)
{
  int64_t pub_m = -1, sub_m = -1, next = 0;
  uint32_t seq = 0;
  std::string payload;
  while (g_ready_us.load() < 0 && esp_timer_get_time() < 60000000) {
    const int64_t now = esp_timer_get_time();
    if (pub_m < 0 && g_pub.matched_reader_count() > 0) pub_m = now;
    if (sub_m < 0 && g_sub.matched()) sub_m = now;
    if (now >= next) {
      char head[48];
      std::snprintf(head, sizeof(head), "W:%03" PRIu32 " T:%016" PRId64 " ", seq++, now);
      payload = head;
      payload.resize(512, 'x');
      std_msgs::msg::String msg;
      msg.data = payload;
      g_pub.publish(msg);
      next = now + static_cast<int64_t>(BOOT_WARMUP_MS) * 1000;
    }
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  std::printf("BOOT_STAGE system=mros2 net_ms=%" PRId64 " init_ms=%" PRId64 " node_ms=%" PRId64
              " endpoints_ms=%" PRId64 " pub_matched_ms=%" PRId64 " sub_matched_ms=%" PRId64
              " ready_ms=%" PRId64 " warmup_sent=%" PRIu32 "\n",
              ms(t_net), ms(t_init), ms(t_node), ms(t_ep), ms(pub_m), ms(sub_m),
              ms(g_ready_us.load()), seq);
  std::printf("COMPARE_READY system=mros2 ready_ms=%" PRId64 "\n", ms(g_ready_us.load()));
  std::printf("COMPARE_MISSING system=mros2 count=0 sequences=\n");
  std::fflush(stdout);
  vTaskDelete(nullptr);
}
}  // namespace

extern "C" void app_main(void)
{
  if (!mros2_platform_network_connect()) {
    std::printf("COMPARE_ABORT stage=network\n");
    return;
  }
  t_net = esp_timer_get_time();
  mros2::init(0, nullptr);
  t_init = esp_timer_get_time();
  static mros2::Node node = mros2::Node::create_node("boot_probe");
  t_node = esp_timer_get_time();
  g_pub = node.create_publisher<std_msgs::msg::String>("system_compare", mros2::QoSProfile::reliable());
  g_sub = node.create_subscription<std_msgs::msg::String>("system_compare_reply", mros2::QoSProfile::reliable(), on_reply);
  t_ep = esp_timer_get_time();
  if (xTaskCreate(probe_task, "Boot", 8192, nullptr, 20, nullptr) != pdPASS) {
    std::printf("COMPARE_ABORT stage=task\n");
  }
  for (;;) {
    mros2::spin();
  }
}
