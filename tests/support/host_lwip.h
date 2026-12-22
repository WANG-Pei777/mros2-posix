/* lwIP and task functions for host tests that build the real embeddedRTPS
 * (and mros2) sources. Tasks run on std::thread and can be made to fail by
 * name; every UDP datagram is captured instead of sent. */
#ifndef MROS2_POSIX_TESTS_HOST_LWIP_H
#define MROS2_POSIX_TESTS_HOST_LWIP_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "lwip/netif.h"
#include "lwip/sys.h"

namespace host_lwip {

using Clock = std::chrono::steady_clock;
extern const Clock::time_point startTime;

inline void sleepMs(uint32_t ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// ---- tasks ----
extern std::mutex taskMutex;
extern std::map<std::string, int> liveTasks;
extern std::map<std::string, int> createdTasks;
extern std::set<std::string> failingTasks;
extern thread_local const char *currentTask;
// While set, any lwIP call from a task counts as a late access.
extern std::atomic<bool> tasksMustBeStopped;
extern std::atomic<int> lateAccesses;
void noteAccess();
// When set, the SPDP task stays 300 ms in its next mutex lock.
extern std::atomic<bool> slowSpdpLock;
extern std::atomic<int> spdpInsideLock;
// The tasks Domain::completeInit() starts.
extern const std::set<std::string> domainTasks;
int liveCount(const std::string &name);
int createdCount(const std::string &name);
int liveTotal(bool domainTasksOnly);
bool waitForNoTasks(uint32_t timeoutMs, bool domainTasksOnly = true);
void resetTasks(std::set<std::string> failing);
void watchForLateAccesses(uint32_t ms);

// ---- captured datagrams ----
struct CapturedDatagram {
  std::vector<uint8_t> bytes;
  std::string task;  // empty for the test's own thread
  uint32_t destination;  // IPv4 address as stored by lwIP
};
extern std::mutex captureMutex;
extern std::vector<CapturedDatagram> captured;
// Datagrams to these IPv4 addresses fail to send and are not captured. The
// periodic HEARTBEATs of the writers' own tasks ("HBThread*") are exempt, and
// neither arm nor run the send hook below.
extern std::set<uint32_t> failingDestinations;
void setFailingDestinations(std::set<uint32_t> destinations);
extern std::recursive_mutex tcpipCore;
extern struct netif testNetif;

// Runs once, after the next datagram has been sent, just before the sending
// task locks hookMutexTarget again.
extern std::mutex sendHookMutex;
extern std::function<void()> sendHook;
extern sys_mutex_t *hookMutexTarget;
extern bool hookDatagramSent;
std::function<void()> takeSendHook(sys_mutex_t *mutex);
void noteDatagramSent();
void clearCaptured();
std::vector<CapturedDatagram> capturedCopy();

}  // namespace host_lwip

#endif  // MROS2_POSIX_TESTS_HOST_LWIP_H
