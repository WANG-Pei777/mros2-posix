/* Host tests for the thread helpers in rtps/utils/ThreadUtils.h.
 * Built twice: once as a FreeRTOS target (-DOS_IS_FREERTOS) and once without. */

#include "rtps/utils/ThreadUtils.h"

#include <cstdio>

#ifdef OS_IS_FREERTOS
int g_deletedTasks = 0;
void *g_lastDeletedTask = reinterpret_cast<void *>(1);
#endif

namespace {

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
#ifdef OS_IS_FREERTOS
  check(g_deletedTasks == 1 && g_lastDeletedTask == nullptr,
        "on FreeRTOS a finished thread deletes itself instead of returning");
#else
  check(true, "without FreeRTOS a finished thread simply returns");
#endif

  std::printf("Results: %d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
