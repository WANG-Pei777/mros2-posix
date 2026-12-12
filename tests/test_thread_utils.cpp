/* Host tests for the thread helpers in rtps/utils/ThreadUtils.h.
 * Built three times:
 *   - without OS_IS_FREERTOS: a thread ends by returning;
 *   - with OS_IS_FREERTOS only: FreeRTOS names emulated on CMSIS (mros2-posix),
 *     no real FreeRTOS.h, so a thread still ends by returning;
 *   - with OS_IS_FREERTOS and TEST_REAL_FREERTOS (the stub then defines
 *     INC_FREERTOS_H like the real FreeRTOS.h): the task deletes itself. */

#include "rtps/utils/ThreadUtils.h"

#include <atomic>
#include <cstdio>

int g_deletedTasks = 0;
void *g_lastDeletedTask = reinterpret_cast<void *>(1);
int g_sleepCalls = 0;
unsigned g_shortestSleepMs = ~0U;
void (*g_onSleep)() = nullptr;

namespace {

std::atomic<bool> taskActive{true};

int total = 0;
int failed = 0;

void check(bool condition, const char *label) {
  ++total;
  if (condition) {
    std::printf("[PASS] %s\n", label);
  } else {
    ++failed;
    std::printf("[FAIL] %s\n", label);
  }
}

}  // namespace

int main() {
  int task = 0;
  check(!rtps::threadCreated(nullptr),
        "a null handle from sys_thread_new() means the task was not created");
  check(rtps::threadCreated(&task), "a non-null handle means the task exists");

  rtps::exitCurrentThread();
#if defined(OS_IS_FREERTOS) && defined(TEST_REAL_FREERTOS)
  check(g_deletedTasks == 1 && g_lastDeletedTask == nullptr,
        "on FreeRTOS a finished thread deletes itself instead of returning");
#else
  check(g_deletedTasks == 0,
        "without a real FreeRTOS a finished thread returns, no vTaskDelete");
#endif

  // The task clears its flag during the third sleep of the waiting task.
  g_onSleep = [] {
    if (g_sleepCalls == 3) {
      taskActive.store(false);
    }
  };
  rtps::waitForThreadExit(taskActive);
  check(g_sleepCalls == 3, "waitForThreadExit() returns once the flag is clear");
  check(g_shortestSleepMs >= 10,
        "each check sleeps at least one tick of a 100 Hz FreeRTOS tick");

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
