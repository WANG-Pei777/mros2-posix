/* F3-a board evaluation: heap cost of one RTPS endpoint and how many fit.
 *
 * Creates endpoints one at a time through rtps::Domain (not the mros2 API,
 * which restarts the board when a slot is missing) until creation fails:
 *   1. Stateful writers  (Reliable,    std_msgs/String, topic f3_mem_w<k>)
 *   2. Stateless writers (Best Effort, topic f3_mem_b<k>)
 *   3. Stateful readers  (Reliable,    topic f3_mem_r<k>)
 *   4. Stateless readers (Best Effort, topic f3_mem_s<k>)
 * and prints the free heap after each one. Nothing is matched or sent; the
 * numbers are the static cost of the endpoint objects and their SEDP entries.
 *
 * With MROS2_RTPS_LAZY_HB_THREAD=1 a Reliable Writer has no HEARTBEAT task
 * until its first sample, so step 1 measures standby Writers. Step 5 then
 * writes one sample on each of the first kActivate Writers and prints the
 * heap each activation costs (the HEARTBEAT task) and whether it started.
 *
 * Console lines:
 *   F3M stage=start|done heap_free=.. heap_min=..
 *   F3M kind=<stateful_writer|stateless_writer|stateful_reader|stateless_reader>
 *       n=<k> ok=<0|1> heap_free=.. heap_min=.. delta=<bytes vs previous>
 *   F3M summary kind=.. created=.. mean_delta=..
 *   F3M activate n=<k> ok=<0|1> hb_started=<0|1> heap_free=.. delta=..
 *
 * generator hint: create_publisher<std_msgs::msg::String> create_subscription
 */
// generator hint: create_subscription<std_msgs::msg::String>

#include "mros2.h"
#include "mros2-platform.h"
#include "rtps/entities/Domain.h"
#include "rtps/entities/StatefulWriter.h"
#include "std_msgs/msg/string.hpp"

#include "esp_heap_caps.h"
#include "posix_mem.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>

namespace mros2 {
extern rtps::Domain *domain_ptr;  // defined in mros2.cpp, set by mros2::init
}

namespace {

constexpr const char *kType = "std_msgs::msg::dds_::String_";
constexpr int kMaxTry = 32;
constexpr uint32_t kSettleMs = 200;
constexpr int kActivate = 3;
rtps::Writer *g_statefulWriters[kMaxTry] = {};

uint32_t heap_free() { return static_cast<uint32_t>(esp_get_free_heap_size()); }
uint32_t heap_min() { return static_cast<uint32_t>(esp_get_minimum_free_heap_size()); }


enum class Kind { StatefulWriter, StatelessWriter, StatefulReader, StatelessReader };

const char *kind_name(Kind kind)
{
  switch (kind) {
  case Kind::StatefulWriter: return "stateful_writer";
  case Kind::StatelessWriter: return "stateless_writer";
  case Kind::StatefulReader: return "stateful_reader";
  default: return "stateless_reader";
  }
}

bool create_one(rtps::Participant &part, Kind kind, int k)
{
  char topic[32];
  const char prefix = kind == Kind::StatefulWriter ? 'w'
                      : kind == Kind::StatelessWriter ? 'b'
                      : kind == Kind::StatefulReader ? 'r' : 's';
  std::snprintf(topic, sizeof(topic), "rt/f3_mem_%c%d", prefix, k);
  rtps::Domain &domain = *mros2::domain_ptr;
  switch (kind) {
  case Kind::StatefulWriter:
    g_statefulWriters[k] = domain.createWriter(part, topic, kType, true);
    return g_statefulWriters[k] != nullptr;
  case Kind::StatelessWriter:
    return domain.createWriter(part, topic, kType, false) != nullptr;
  case Kind::StatefulReader:
    return domain.createReader(part, topic, kType, true) != nullptr;
  default:
    return domain.createReader(part, topic, kType, false) != nullptr;
  }
}

void measure(rtps::Participant &part, Kind kind)
{
  uint32_t previous = heap_free();
  uint32_t first = previous;
  int created = 0;
  for (int k = 0; k < kMaxTry; ++k) {
    const bool ok = create_one(part, kind, k);
    vTaskDelay(pdMS_TO_TICKS(kSettleMs));
    const uint32_t now = heap_free();
    std::printf("F3M kind=%s n=%d ok=%d heap_free=%" PRIu32 " heap_min=%" PRIu32
                " delta=%" PRId32 POSIX_MEM_FMT "\n",
                kind_name(kind), k + 1, ok ? 1 : 0, now, heap_min(),
                static_cast<int32_t>(previous) - static_cast<int32_t>(now) POSIX_MEM_ARGS);
    previous = now;
    if (!ok) {
      break;
    }
    ++created;
  }
  const int32_t total = static_cast<int32_t>(first) - static_cast<int32_t>(previous);
  std::printf("F3M summary kind=%s created=%d mean_delta=%" PRId32 "\n", kind_name(kind),
              created, created > 0 ? total / created : 0);
}

void activate()
{
  // One small sample per Writer; with the lazy flag this starts its task.
  static const uint8_t sample[] = {0x00, 0x01, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
                                   'h', 'i', '!', '!', 0x00, 0x00, 0x00, 0x00};
  for (int k = 0; k < kActivate && g_statefulWriters[k] != nullptr; ++k) {
    const uint32_t before = heap_free();
    auto *writer = static_cast<rtps::StatefulWriter *>(g_statefulWriters[k]);
    const bool ok = writer->newChange(rtps::ChangeKind_t::ALIVE, sample, sizeof(sample)) != nullptr;
    vTaskDelay(pdMS_TO_TICKS(kSettleMs));
    const uint32_t now = heap_free();
    std::printf("F3M activate n=%d ok=%d hb_started=%d heap_free=%" PRIu32 " delta=%" PRId32 POSIX_MEM_FMT "\n",
                k + 1, ok ? 1 : 0, writer->heartbeatThreadStarted() ? 1 : 0, now,
                static_cast<int32_t>(before) - static_cast<int32_t>(now) POSIX_MEM_ARGS);
  }
}

}  // namespace

extern "C" void app_main(void)
{
  if (!mros2_platform_network_connect()) {
    std::printf("F3M stage=network_failed\n");
    return;
  }
  mros2::init(0, nullptr);
  mros2::Node node = mros2::Node::create_node("f3_endpoint_mem");
  vTaskDelay(pdMS_TO_TICKS(1000));
  std::printf("F3M stage=start heap_free=%" PRIu32 " heap_min=%" PRIu32 POSIX_MEM_FMT "\n",
              heap_free(), heap_min() POSIX_MEM_ARGS);
  for (Kind kind : {Kind::StatefulWriter, Kind::StatelessWriter, Kind::StatefulReader,
                    Kind::StatelessReader}) {
    measure(*node.part, kind);
  }
  activate();
  std::printf("F3M stage=done heap_free=%" PRIu32 " heap_min=%" PRIu32 POSIX_MEM_FMT "\n",
              heap_free(), heap_min() POSIX_MEM_ARGS);
  std::fflush(stdout);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
