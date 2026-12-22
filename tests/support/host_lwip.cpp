/* lwIP and task functions for host tests that build the real embeddedRTPS
 * (and mros2) sources: tasks run on std::thread and can be made to fail by
 * name, and every UDP datagram is captured instead of sent. */

#include "host_lwip.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>

#include "lwip/igmp.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

namespace host_lwip {

const Clock::time_point startTime = Clock::now();

// ---- tasks -----------------------------------------------------------------

std::mutex taskMutex;
std::map<std::string, int> liveTasks;
std::map<std::string, int> createdTasks;
std::set<std::string> failingTasks;
thread_local const char *currentTask = nullptr;

// While set, any lwIP call from a task counts as a late access: the tasks
// were expected to have stopped.
std::atomic<bool> tasksMustBeStopped{false};
std::atomic<int> lateAccesses{0};

void noteAccess() {
  if (currentTask != nullptr && tasksMustBeStopped.load()) {
    ++lateAccesses;
  }
}

// When set, the SPDP task stays 300 ms in its next mutex lock, as if
// preempted in the middle of an announcement.
std::atomic<bool> slowSpdpLock{false};
std::atomic<int> spdpInsideLock{0};

int liveCount(const std::string &name) {
  std::lock_guard<std::mutex> guard(taskMutex);
  auto it = liveTasks.find(name);
  return it == liveTasks.end() ? 0 : it->second;
}

int createdCount(const std::string &name) {
  std::lock_guard<std::mutex> guard(taskMutex);
  auto it = createdTasks.find(name);
  return it == createdTasks.end() ? 0 : it->second;
}

// The tasks completeInit() starts. Each reliable writer also has a HEARTBEAT
// task, which belongs to the endpoint and ends when the endpoint is destroyed.
const std::set<std::string> domainTasks = {"WriterThread", "ReaderThread",
                                           "SPDPThread", "QoSMonitor"};

int liveTotal(bool domainTasksOnly) {
  std::lock_guard<std::mutex> guard(taskMutex);
  int sum = 0;
  for (const auto &entry : liveTasks) {
    if (!domainTasksOnly || domainTasks.count(entry.first) != 0) {
      sum += entry.second;
    }
  }
  return sum;
}

// A task clears its active flag as its last access to the Domain and only
// then returns; allow it that last step.
bool waitForNoTasks(uint32_t timeoutMs, bool domainTasksOnly) {
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
  while (liveTotal(domainTasksOnly) != 0) {
    if (Clock::now() > deadline) {
      std::lock_guard<std::mutex> guard(taskMutex);
      for (const auto &entry : liveTasks) {
        if (entry.second != 0) {
          std::printf("    still running: %s x%d\n", entry.first.c_str(),
                      entry.second);
        }
      }
      return false;
    }
    sleepMs(1);
  }
  return true;
}

void resetTasks(std::set<std::string> failing) {
  std::lock_guard<std::mutex> guard(taskMutex);
  createdTasks.clear();
  failingTasks = std::move(failing);
}

void watchForLateAccesses(uint32_t ms) {
  lateAccesses = 0;
  tasksMustBeStopped = true;
  sleepMs(ms);
  tasksMustBeStopped = false;
}

// ---- lwIP objects ----------------------------------------------------------

struct Semaphore {
  std::mutex mutex;
  std::condition_variable cv;
  uint32_t count = 0;
};

std::mutex captureMutex;
std::vector<CapturedDatagram> captured;
std::set<uint32_t> failingDestinations;
std::recursive_mutex tcpipCore;
struct netif testNetif {};

// Runs once, after the next datagram has been sent, just before the sending
// task locks hookMutexTarget again: the window between a writer sending a
// DATA and progress() locking the writer again.
std::mutex sendHookMutex;
std::function<void()> sendHook;
sys_mutex_t *hookMutexTarget = nullptr;
bool hookDatagramSent = false;

// The periodic HEARTBEAT tasks of the writers run on their own timing. They
// neither arm nor run the send hook, and their datagrams are never failed.
bool isPeriodicHeartbeatTask() {
  return currentTask != nullptr && std::strncmp(currentTask, "HBThread", 8) == 0;
}

std::function<void()> takeSendHook(sys_mutex_t *mutex) {
  if (isPeriodicHeartbeatTask()) {
    return nullptr;
  }
  std::lock_guard<std::mutex> guard(sendHookMutex);
  if (!sendHook || !hookDatagramSent || mutex != hookMutexTarget) {
    return nullptr;
  }
  auto hook = std::move(sendHook);
  sendHook = nullptr;
  return hook;
}

void noteDatagramSent() {
  if (isPeriodicHeartbeatTask()) {
    return;
  }
  std::lock_guard<std::mutex> guard(sendHookMutex);
  hookDatagramSent = static_cast<bool>(sendHook);
}

void setFailingDestinations(std::set<uint32_t> destinations) {
  std::lock_guard<std::mutex> guard(captureMutex);
  failingDestinations = std::move(destinations);
}

void clearCaptured() {
  std::lock_guard<std::mutex> guard(captureMutex);
  captured.clear();
}

std::vector<CapturedDatagram> capturedCopy() {
  std::lock_guard<std::mutex> guard(captureMutex);
  return captured;
}

}  // namespace host_lwip

using namespace host_lwip;

extern "C" {
struct netif *netif_default = &testNetif;
const ip_addr_t ip_addr_any = {};

err_t sys_mutex_new(sys_mutex_t *mutex) {
  *mutex = reinterpret_cast<sys_mutex_t>(new std::mutex());
  return ERR_OK;
}
void sys_mutex_free(sys_mutex_t *mutex) {
  delete reinterpret_cast<std::mutex *>(*mutex);
  *mutex = nullptr;
}
void sys_mutex_lock(sys_mutex_t *mutex) {
  noteAccess();
  if (auto hook = takeSendHook(mutex)) {
    hook();
  }
  if (currentTask != nullptr && std::strcmp(currentTask, "SPDPThread") == 0 &&
      slowSpdpLock.exchange(false)) {
    ++spdpInsideLock;
    sleepMs(300);
    reinterpret_cast<std::mutex *>(*mutex)->lock();
    --spdpInsideLock;
    return;
  }
  reinterpret_cast<std::mutex *>(*mutex)->lock();
}
void sys_mutex_unlock(sys_mutex_t *mutex) {
  reinterpret_cast<std::mutex *>(*mutex)->unlock();
}

err_t sys_sem_new(sys_sem_t *sem, u8_t count) {
  auto *semaphore = new Semaphore();
  semaphore->count = count;
  *sem = reinterpret_cast<sys_sem_t>(semaphore);
  return ERR_OK;
}
void sys_sem_free(sys_sem_t *sem) {
  delete reinterpret_cast<Semaphore *>(*sem);
  *sem = nullptr;
}
int sys_sem_valid(sys_sem_t *sem) { return *sem != nullptr; }
void sys_sem_signal(sys_sem_t *sem) {
  auto *semaphore = reinterpret_cast<Semaphore *>(*sem);
  std::lock_guard<std::mutex> guard(semaphore->mutex);
  ++semaphore->count;
  semaphore->cv.notify_one();
}
u32_t sys_arch_sem_wait(sys_sem_t *sem, u32_t timeout) {
  noteAccess();
  auto *semaphore = reinterpret_cast<Semaphore *>(*sem);
  std::unique_lock<std::mutex> lock(semaphore->mutex);
  const auto begin = Clock::now();
  auto ready = [semaphore] { return semaphore->count > 0; };
  if (timeout == 0) {
    semaphore->cv.wait(lock, ready);
  } else if (!semaphore->cv.wait_for(lock, std::chrono::milliseconds(timeout),
                                     ready)) {
    return SYS_ARCH_TIMEOUT;
  }
  --semaphore->count;
  return static_cast<u32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                Clock::now() - begin)
                                .count());
}

sys_thread_t sys_thread_new(const char *name, lwip_thread_fn function,
                            void *arg, int, int) {
  const std::string taskName = name;
  {
    std::lock_guard<std::mutex> guard(taskMutex);
    if (failingTasks.count(taskName) != 0) {
      return sys_thread_t{};
    }
    ++createdTasks[taskName];
    ++liveTasks[taskName];
  }
  std::thread([taskName, function, arg] {
    currentTask = taskName.c_str();
    function(arg);
    std::lock_guard<std::mutex> guard(taskMutex);
    --liveTasks[taskName];
  }).detach();
  static int handle;
  return reinterpret_cast<sys_thread_t>(&handle);
}

void sys_msleep(u32_t ms) {
  noteAccess();
  sleepMs(ms);
}
u32_t sys_now(void) {
  return static_cast<u32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                Clock::now() - startTime)
                                .count());
}
void sys_lock_tcpip_core(void) { tcpipCore.lock(); }
void sys_unlock_tcpip_core(void) { tcpipCore.unlock(); }

uint32_t osKernelGetTickCount(void) { return sys_now(); }
osStatus_t osDelay(uint32_t ticks) {
  sleepMs(ticks);
  return osOK;
}
char *ip4addr_ntoa(const ip4_addr_t *) {
  static char text[] = "0.0.0.0";
  return text;
}
err_t igmp_joingroup(const ip4_addr_t *, const ip4_addr_t *) { return ERR_OK; }

struct udp_pcb *udp_new(void) {
  return static_cast<struct udp_pcb *>(std::calloc(1, sizeof(struct udp_pcb)));
}
void udp_remove(struct udp_pcb *pcb) { std::free(pcb); }
err_t udp_bind(struct udp_pcb *, const ip_addr_t *, u16_t) { return ERR_OK; }
void udp_recv(struct udp_pcb *, udp_recv_fn, void *) {}
err_t udp_sendto(struct udp_pcb *, struct pbuf *p, const ip_addr_t *address,
                 u16_t) {
  noteAccess();
  const uint32_t destination = address->addr;
  {
    std::lock_guard<std::mutex> guard(captureMutex);
    // The periodic HEARTBEATs are never made to fail: they would add to the
    // writer's failure count at random.
    if (!isPeriodicHeartbeatTask() && failingDestinations.count(destination) != 0) {
      return ERR_MEM;
    }
  }
  noteDatagramSent();
  CapturedDatagram datagram;
  datagram.destination = destination;
  datagram.task = currentTask != nullptr ? currentTask : "";
  for (struct pbuf *q = p; q != nullptr; q = q->next) {
    const auto *bytes = static_cast<const uint8_t *>(q->payload);
    datagram.bytes.insert(datagram.bytes.end(), bytes, bytes + q->len);
  }
  std::lock_guard<std::mutex> guard(captureMutex);
  captured.push_back(std::move(datagram));
  return ERR_OK;
}

struct pbuf *pbuf_alloc(pbuf_layer, u16_t length, pbuf_type) {
  noteAccess();
  auto *p = static_cast<struct pbuf *>(std::calloc(1, sizeof(struct pbuf)));
  p->payload = std::calloc(1, length == 0 ? 1 : length);
  p->len = length;
  p->tot_len = length;
  p->ref = 1;
  return p;
}
void pbuf_ref(struct pbuf *p) { ++p->ref; }
u8_t pbuf_free(struct pbuf *p) {
  u8_t freed = 0;
  while (p != nullptr && --p->ref == 0) {
    struct pbuf *next = p->next;
    std::free(p->payload);
    std::free(p);
    ++freed;
    p = next;
  }
  return freed;
}
void pbuf_cat(struct pbuf *head, struct pbuf *tail) {
  struct pbuf *p = head;
  for (; p->next != nullptr; p = p->next) {
    p->tot_len = static_cast<u16_t>(p->tot_len + tail->tot_len);
  }
  p->tot_len = static_cast<u16_t>(p->tot_len + tail->tot_len);
  p->next = tail;
}
err_t pbuf_take_at(struct pbuf *buf, const void *data, u16_t len,
                   u16_t offset) {
  const auto *source = static_cast<const uint8_t *>(data);
  for (struct pbuf *q = buf; q != nullptr && len > 0; q = q->next) {
    if (offset >= q->len) {
      offset = static_cast<u16_t>(offset - q->len);
      continue;
    }
    const u16_t chunk = std::min<u16_t>(static_cast<u16_t>(q->len - offset), len);
    std::memcpy(static_cast<uint8_t *>(q->payload) + offset, source, chunk);
    source += chunk;
    len = static_cast<u16_t>(len - chunk);
    offset = 0;
  }
  return len == 0 ? ERR_OK : ERR_MEM;
}
err_t pbuf_copy(struct pbuf *to, const struct pbuf *from) {
  std::vector<uint8_t> bytes;
  for (const struct pbuf *q = from; q != nullptr; q = q->next) {
    const auto *data = static_cast<const uint8_t *>(q->payload);
    bytes.insert(bytes.end(), data, data + q->len);
  }
  return pbuf_take_at(to, bytes.data(), static_cast<u16_t>(bytes.size()), 0);
}
}  // extern "C"
