// Host stand-in for lwIP's sys.h: a thread handle is a pointer, as on the
// FreeRTOS (ESP-IDF, STM32) and CMSIS ports.
#ifndef TEST_THREAD_STUBS_LWIP_SYS_H
#define TEST_THREAD_STUBS_LWIP_SYS_H
typedef void *sys_thread_t;
#ifdef OS_IS_FREERTOS
#define INC_FREERTOS_H // as the real FreeRTOS.h does
extern int g_deletedTasks;
extern void *g_lastDeletedTask;
inline void vTaskDelete(void *task) {
  ++g_deletedTasks;
  g_lastDeletedTask = task;
}
#endif
#endif
