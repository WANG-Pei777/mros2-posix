// Host stand-in for lwIP's sys.h: a thread handle is a pointer, as on the
// FreeRTOS (ESP-IDF, STM32) and CMSIS ports. vTaskDelete() is always declared,
// so a build that must not delete the task still compiles a call to it and
// the test can see that it was not made.
#ifndef TEST_THREAD_STUBS_LWIP_SYS_H
#define TEST_THREAD_STUBS_LWIP_SYS_H
typedef void *sys_thread_t;
#ifdef TEST_REAL_FREERTOS
#define INC_FREERTOS_H // as the real FreeRTOS.h does
#endif
extern int g_deletedTasks;
extern void *g_lastDeletedTask;
inline void vTaskDelete(void *task) {
  ++g_deletedTasks;
  g_lastDeletedTask = task;
}
// Records each sleep and lets the test end a wait from inside it.
extern int g_sleepCalls;
extern unsigned g_shortestSleepMs;
extern void (*g_onSleep)();
inline void sys_msleep(unsigned ms) {
  ++g_sleepCalls;
  if (ms < g_shortestSleepMs) {
    g_shortestSleepMs = ms;
  }
  if (g_onSleep != nullptr) {
    g_onSleep();
  }
}
#endif
