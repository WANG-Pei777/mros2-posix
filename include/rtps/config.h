/*
The MIT License
Copyright (c) 2019 Lehrstuhl Informatik 11 - RWTH Aachen University
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE

This file is part of embeddedRTPS.

Author: i11 - Embedded Software, RWTH Aachen University
*/

#ifndef RTPS_CONFIG_H
#define RTPS_CONFIG_H

#include "rtps/common/types.h"
#include <cstdlib>

/* need to add for mROS 2 */
#include "mros2/freertos_conversion.h"

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#endif

#ifndef MROS2_RTPS_HISTORY_CAPACITY
#define MROS2_RTPS_HISTORY_CAPACITY 10
#endif

#ifndef MROS2_RTPS_STATELESS_HISTORY_CAPACITY
#define MROS2_RTPS_STATELESS_HISTORY_CAPACITY MROS2_RTPS_HISTORY_CAPACITY
#endif

#ifndef MROS2_RTPS_HEARTBEAT_PERIOD_MS
#define MROS2_RTPS_HEARTBEAT_PERIOD_MS 4000
#endif

// Delay of the event-driven HEARTBEAT that follows new DATA to a Reliable
// Reader. 0 keeps only the periodic HEARTBEAT.
#ifndef MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS
#define MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS 0
#endif

// HazardBeat (future plan 3, research prototype): learned timing of extra
// repair HEARTBEATs. 1 compiles it in, still off until the Writer's
// setHazardBeat(true); 0 leaves the Writer as it was.
#ifndef MROS2_RTPS_HAZARDBEAT
#define MROS2_RTPS_HAZARDBEAT 0
#endif

#ifndef MROS2_QOS_MONITOR_PERIOD_MS
#define MROS2_QOS_MONITOR_PERIOD_MS 10
#endif

#ifndef MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK
#define MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK 0
#endif

#if MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK != 0 && \
    MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK != 1
#error "MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK must be 0 or 1"
#endif

namespace rtps
{

#define IS_LITTLE_ENDIAN 1

// define only if using FreeRTOS
#define OS_IS_FREERTOS

namespace Config
{
const VendorId_t VENDOR_ID = {13, 37};
/* the IP address for RTPS is set at start-up from NETIF_IPADDR in include/netif.h
 * (see mros2_platform_network_connect() in include/mros2-platform.h) */
//const std::array<uint8_t, 4> IP_ADDRESS = {
//    192, 168, 11, 107
//}; // Needs to be set in lwipcfg.h too.
extern std::array<uint8_t, 4> IP_ADDRESS;
const GuidPrefix_t BASE_GUID_PREFIX{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12};

// ROS_DOMAIN_ID; overridable for host interop tests (interop/).
#ifndef MROS2_RTPS_DOMAIN_ID
#define MROS2_RTPS_DOMAIN_ID 0
#endif
static_assert(MROS2_RTPS_DOMAIN_ID >= 0 && MROS2_RTPS_DOMAIN_ID <= 232,
              "RTPS over UDP supports domain ids 0..232");
#ifdef MROS2_RTPS_DOMAIN_FROM_ENV
// Host interop only: one binary for parallel runs (ROS_DOMAIN_ID).
inline const uint8_t DOMAIN_ID = [] {
  const char *value = std::getenv("ROS_DOMAIN_ID");
  const int id = value != nullptr ? std::atoi(value) : MROS2_RTPS_DOMAIN_ID;
  return static_cast<uint8_t>(id >= 0 && id <= 232 ? id : 0);
}();
#else
const uint8_t DOMAIN_ID = MROS2_RTPS_DOMAIN_ID;
#endif
#ifndef MROS2_RTPS_NUM_STATELESS_WRITERS
#define MROS2_RTPS_NUM_STATELESS_WRITERS 4
#endif
const uint8_t NUM_STATELESS_WRITERS = MROS2_RTPS_NUM_STATELESS_WRITERS;
const uint8_t NUM_STATELESS_READERS = 4;
// Pre-configured remote participant (ROS2 in WSL2) for SEDP unicast discovery.
// scripts/validation/qos_set_remote_ip.sh generates config_local.h with the current
// machine's WSL IP. The fallback value below is only a public placeholder.
#if defined(__has_include)
#if __has_include("config_local.h")
#include "config_local.h"
#else
const std::array<uint8_t, 4> REMOTE_PARTICIPANT_IP{192, 168, 0, 2};
#endif
#else
const std::array<uint8_t, 4> REMOTE_PARTICIPANT_IP{192, 168, 0, 2};
#endif
const uint16_t REMOTE_SPDP_PORT = 7401;
const uint16_t REMOTE_SEDP_PORT = 7410;
// Fast DDS domain-0 user-data port for the configured remote participant.
const uint16_t REMOTE_USER_DATA_PORT = 7411;

#ifndef MROS2_RTPS_NUM_STATEFUL_READERS
#define MROS2_RTPS_NUM_STATEFUL_READERS 8
#endif
const uint8_t NUM_STATEFUL_READERS = MROS2_RTPS_NUM_STATEFUL_READERS;
#ifndef MROS2_RTPS_NUM_STATEFUL_WRITERS
#define MROS2_RTPS_NUM_STATEFUL_WRITERS 8
#endif
const uint8_t NUM_STATEFUL_WRITERS = MROS2_RTPS_NUM_STATEFUL_WRITERS;
const uint8_t MAX_NUM_PARTICIPANTS = 1;
#ifndef MROS2_RTPS_NUM_WRITERS_PER_PARTICIPANT
#define MROS2_RTPS_NUM_WRITERS_PER_PARTICIPANT 16
#endif
const uint8_t NUM_WRITERS_PER_PARTICIPANT = MROS2_RTPS_NUM_WRITERS_PER_PARTICIPANT;
const uint8_t NUM_READERS_PER_PARTICIPANT = 16;
const uint8_t NUM_WRITER_PROXIES_PER_READER = 6;
const uint8_t NUM_READER_PROXIES_PER_WRITER = 6;

// Remote endpoints kept for local endpoints created later (matched ones are
// kept too, so this bounds the remote endpoints a late local endpoint can
// see). When full, new remote endpoints are dropped with a warning and
// counted (SEDPAgent::getNumDroppedRemote*).
#ifndef MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS
#define MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS 15
#endif
#ifndef MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS
#define MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS 15
#endif
static_assert(MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS >= 1 &&
                  MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS <= 255 &&
                  MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS >= 1 &&
                  MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS <= 255,
              "unmatched remote endpoint tables must hold 1..255 entries");
const uint8_t MAX_NUM_UNMATCHED_REMOTE_WRITERS = MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS;
const uint8_t MAX_NUM_UNMATCHED_REMOTE_READERS = MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS;

const uint8_t MAX_NUM_READER_CALLBACKS = 5;

static_assert(MROS2_RTPS_STATELESS_HISTORY_CAPACITY > 0 &&
                  MROS2_RTPS_STATELESS_HISTORY_CAPACITY <= 255,
              "MROS2_RTPS_STATELESS_HISTORY_CAPACITY must fit uint8_t");
const uint8_t HISTORY_SIZE_STATELESS =
    static_cast<uint8_t>(MROS2_RTPS_STATELESS_HISTORY_CAPACITY);
static_assert(MROS2_RTPS_HISTORY_CAPACITY > 0 &&
                  MROS2_RTPS_HISTORY_CAPACITY <= 255,
              "MROS2_RTPS_HISTORY_CAPACITY must fit uint8_t");
const uint8_t HISTORY_SIZE_STATEFUL =
    static_cast<uint8_t>(MROS2_RTPS_HISTORY_CAPACITY);

// Name buffers include the terminating NUL. Service types need more than
// the old 40: "example_interfaces::srv::dds_::AddTwoInts_Response_" is 51
// characters. Remote endpoints with longer names cannot be matched (SEDP
// parsing rejects them). Each local endpoint's TopicData carries both
// buffers; unmatched remote endpoints keep only hashes.
#ifndef MROS2_RTPS_MAX_TYPENAME_LENGTH
#define MROS2_RTPS_MAX_TYPENAME_LENGTH 64
#endif
#ifndef MROS2_RTPS_MAX_TOPICNAME_LENGTH
#define MROS2_RTPS_MAX_TOPICNAME_LENGTH 40
#endif
static_assert(MROS2_RTPS_MAX_TYPENAME_LENGTH >= 40 &&
                  MROS2_RTPS_MAX_TYPENAME_LENGTH <= 255 &&
                  MROS2_RTPS_MAX_TOPICNAME_LENGTH >= 40 &&
                  MROS2_RTPS_MAX_TOPICNAME_LENGTH <= 255,
              "name buffers must fit uint8_t and the previous 40");
const uint8_t MAX_TYPENAME_LENGTH = MROS2_RTPS_MAX_TYPENAME_LENGTH;
const uint8_t MAX_TOPICNAME_LENGTH = MROS2_RTPS_MAX_TOPICNAME_LENGTH;

const int HEARTBEAT_STACKSIZE = 4096;          // byte
const int THREAD_POOL_WRITER_STACKSIZE = 4096; // byte
const int THREAD_POOL_READER_STACKSIZE = 4096; // byte
const uint16_t SPDP_WRITER_STACKSIZE = 4096;   // byte

static_assert(MROS2_RTPS_HEARTBEAT_PERIOD_MS > 0 &&
                  MROS2_RTPS_HEARTBEAT_PERIOD_MS <= 65535,
              "MROS2_RTPS_HEARTBEAT_PERIOD_MS must fit uint16_t");
const uint16_t SF_WRITER_HB_PERIOD_MS =
    static_cast<uint16_t>(MROS2_RTPS_HEARTBEAT_PERIOD_MS);
static_assert(MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS >= 0 &&
                  MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS <
                      MROS2_RTPS_HEARTBEAT_PERIOD_MS,
              "MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS must be below the "
              "periodic HEARTBEAT period");
const uint16_t SF_WRITER_EVENT_HB_DELAY_MS =
    static_cast<uint16_t>(MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS);
// Lazy HEARTBEAT thread: a user-defined Reliable Writer creates its periodic
// HEARTBEAT task (HEARTBEAT_STACKSIZE of heap) only when its first sample is
// written, not when the Writer is created. A Writer that is matched but has
// not published yet (a warm standby endpoint) then costs about as little heap
// as a Best Effort Writer. Built-in SEDP Writers always start at once.
#ifndef MROS2_RTPS_LAZY_HB_THREAD
#define MROS2_RTPS_LAZY_HB_THREAD 0
#endif
#if MROS2_RTPS_LAZY_HB_THREAD != 0 && MROS2_RTPS_LAZY_HB_THREAD != 1
#error "MROS2_RTPS_LAZY_HB_THREAD must be 0 or 1"
#endif
constexpr bool LAZY_HB_THREAD = MROS2_RTPS_LAZY_HB_THREAD == 1;
// With the lazy task: a Writer that published nothing for this long and whose
// Readers acknowledged everything ends its HEARTBEAT task and returns the
// stack; the next sample starts it again. 0 keeps the task once started.
#ifndef MROS2_RTPS_HB_IDLE_STOP_MS
#define MROS2_RTPS_HB_IDLE_STOP_MS 0
#endif
static_assert(MROS2_RTPS_HB_IDLE_STOP_MS >= 0,
              "MROS2_RTPS_HB_IDLE_STOP_MS must not be negative");
const uint32_t HB_IDLE_STOP_MS = MROS2_RTPS_HB_IDLE_STOP_MS;
static_assert(MROS2_QOS_MONITOR_PERIOD_MS > 0 &&
                  MROS2_QOS_MONITOR_PERIOD_MS <= 1000,
              "MROS2_QOS_MONITOR_PERIOD_MS must fit the supported range");
const uint16_t QOS_MONITOR_PERIOD_MS =
    static_cast<uint16_t>(MROS2_QOS_MONITOR_PERIOD_MS);
#ifdef ESP_PLATFORM
const uint16_t QOS_MONITOR_EFFECTIVE_PERIOD_MS = static_cast<uint16_t>(
    ((MROS2_QOS_MONITOR_PERIOD_MS + portTICK_PERIOD_MS - 1) /
     portTICK_PERIOD_MS) *
    portTICK_PERIOD_MS);
static_assert(QOS_MONITOR_EFFECTIVE_PERIOD_MS >= QOS_MONITOR_PERIOD_MS,
              "QoS monitor period must not be shortened by tick conversion");
static_assert(QOS_MONITOR_EFFECTIVE_PERIOD_MS % portTICK_PERIOD_MS == 0,
              "QoS monitor period must align to a scheduler tick");
#endif
const uint16_t SPDP_RESEND_PERIOD_MS = 1000;
// SEDP refresh: after a new remote participant is discovered, announce every
// local endpoint again (new sequence numbers) this many times, the first after
// SEDP_REFRESH_DELAY_MS and each next one twice as late. A remote participant
// that missed or dropped an announcement then matches from the fresh copy.
// Found on RPi + Fast DDS 2.6 with 15 % loss both ways: endpoints created
// together at start were sometimes never matched by the host. 0 disables.
#ifndef MROS2_RTPS_SEDP_REFRESH_COUNT
#define MROS2_RTPS_SEDP_REFRESH_COUNT 2
#endif
#ifndef MROS2_RTPS_SEDP_REFRESH_DELAY_MS
#define MROS2_RTPS_SEDP_REFRESH_DELAY_MS 1000
#endif
static_assert(MROS2_RTPS_SEDP_REFRESH_COUNT <= 8, "SEDP refresh count must be 0..8");
const uint8_t SEDP_REFRESH_COUNT = MROS2_RTPS_SEDP_REFRESH_COUNT;
const uint32_t SEDP_REFRESH_DELAY_MS = MROS2_RTPS_SEDP_REFRESH_DELAY_MS;
/* Event HEARTBEAT, adaptive delay: EventHeartbeatTuner sets d from the age of
 * first-time repair requests (late requests double d, few halve it; 10..80 ms). */
#ifndef MROS2_RTPS_EVENT_HEARTBEAT_ADAPTIVE
#define MROS2_RTPS_EVENT_HEARTBEAT_ADAPTIVE 0
#endif
const bool SF_WRITER_EVENT_HB_ADAPTIVE = MROS2_RTPS_EVENT_HEARTBEAT_ADAPTIVE != 0;
/* Event HEARTBEAT, evidence gate: arm it only if a Reader requested a repair
 * within the last GATE_MS (0 = always arm). No loss -> no extra packets. */
#ifndef MROS2_RTPS_EVENT_HEARTBEAT_GATE_MS
#define MROS2_RTPS_EVENT_HEARTBEAT_GATE_MS 0
#endif
const uint32_t SF_WRITER_EVENT_HB_GATE_MS = MROS2_RTPS_EVENT_HEARTBEAT_GATE_MS;

/* Deadline-Bounded Heartbeat (DBH, research prototype). Needs
 * MROS2_RTPS_HAZARDBEAT=1 and a give-up deadline D (MROS2_GIVEUP_DEADLINE_MS).
 * Bit 0 (PIG): every DATA to a Reliable Reader carries a non-final HEARTBEAT
 *   in the same datagram, so the Reader answers per sample (no extra packet).
 * Bit 1 (probe): while some sample is unacknowledged for >= WAIT ms and can
 *   still be repaired in time (now + REPAIR <= created + D), a non-final
 *   HEARTBEAT is sent every TAU ms; it stops once no sample can make D.
 * Bit 2 (LCR, last-chance retransmission): once a sample's remaining slack
 *   D - age drops to LC_WINDOW ms (too little for HEARTBEAT->ACKNACK->DATA)
 *   and it is still unacknowledged, its DATA is resent without waiting for a
 *   NACK, every LC_GAP ms, until acknowledged or slack < LC_MIN ms.
 * Any non-zero mode replaces the event HEARTBEAT. 0 = off (default). */
#ifndef MROS2_RTPS_DBH
#define MROS2_RTPS_DBH 0
#endif
#ifndef MROS2_RTPS_DBH_TAU_MS
#define MROS2_RTPS_DBH_TAU_MS 20
#endif
#ifndef MROS2_RTPS_DBH_WAIT_MS
#define MROS2_RTPS_DBH_WAIT_MS 8
#endif
#ifndef MROS2_RTPS_DBH_REPAIR_MS
#define MROS2_RTPS_DBH_REPAIR_MS 10
#endif
#ifndef MROS2_RTPS_DBH_LC_WINDOW_MS
#define MROS2_RTPS_DBH_LC_WINDOW_MS 20
#endif
#ifndef MROS2_RTPS_DBH_LC_GAP_MS
#define MROS2_RTPS_DBH_LC_GAP_MS 5
#endif
#ifndef MROS2_RTPS_DBH_LC_MIN_MS
#define MROS2_RTPS_DBH_LC_MIN_MS 4
#endif
static_assert(MROS2_RTPS_DBH >= 0 && MROS2_RTPS_DBH <= 7, "MROS2_RTPS_DBH must be 0..7");
static_assert(MROS2_RTPS_DBH_LC_GAP_MS > 0 && MROS2_RTPS_DBH_LC_MIN_MS < MROS2_RTPS_DBH_LC_WINDOW_MS,
              "LCR: GAP > 0 and MIN < WINDOW");
const uint8_t DBH_MODE = MROS2_RTPS_DBH;
const uint32_t DBH_TAU_MS = MROS2_RTPS_DBH_TAU_MS;
const uint32_t DBH_WAIT_MS = MROS2_RTPS_DBH_WAIT_MS;
const uint32_t DBH_REPAIR_MS = MROS2_RTPS_DBH_REPAIR_MS;
const uint32_t DBH_LC_WINDOW_MS = MROS2_RTPS_DBH_LC_WINDOW_MS;
const uint32_t DBH_LC_GAP_MS = MROS2_RTPS_DBH_LC_GAP_MS;
const uint32_t DBH_LC_MIN_MS = MROS2_RTPS_DBH_LC_MIN_MS;

/* Remote-confirmed matching: right after announcing a new local Writer, send
 * a HEARTBEAT on the SEDP publications Writer so the remote side acknowledges
 * the announcement within one round trip (Publisher::remote_confirmed()). */
#ifndef MROS2_RTPS_SEDP_CONFIRM_HB
#define MROS2_RTPS_SEDP_CONFIRM_HB 0
#endif
const bool SEDP_CONFIRM_HB = MROS2_RTPS_SEDP_CONFIRM_HB != 0;

/* Discovery ordering: on a new remote participant, send our SPDP announcement
 * to it by unicast BEFORE the SEDP announcements that matching triggers. The
 * remote drops SEDP from a participant it does not know yet. */
#ifndef MROS2_RTPS_SPDP_FIRST
#define MROS2_RTPS_SPDP_FIRST 0
#endif
const bool SPDP_FIRST = MROS2_RTPS_SPDP_FIRST != 0;

/* Bounded repair with self-clocked continuation: an ACKNACK is answered with at
 * most ACKNACK_SEQUENCE_RESPONSE_BUDGET samples; if requests were deferred,
 * a HEARTBEAT follows at once so the reader asks for the rest within one round
 * trip instead of at the next periodic HEARTBEAT. */
#ifndef MROS2_RTPS_ACKNACK_CONTINUE_HB
#define MROS2_RTPS_ACKNACK_CONTINUE_HB 0
#endif
const bool ACKNACK_CONTINUE_HB = MROS2_RTPS_ACKNACK_CONTINUE_HB != 0;

// Reader repair range: a Reliable reader keeps no out-of-order samples, so an
// ACKNACK asks for every sequence number from the first missing one up to the
// highest one known to exist (HEARTBEAT lastSN or a later DATA), at most this
// many. 1 = the original one-per-round-trip behaviour. Found on RPi + Fast DDS
// 2.6 at 15 % loss both ways: repairing the host's 10 SEDP announcements one at
// a time delayed service matching by ~1.7 s and lost the early requests.
#ifndef MROS2_RTPS_NACK_RANGE_BITS
#define MROS2_RTPS_NACK_RANGE_BITS 32
#endif
static_assert(MROS2_RTPS_NACK_RANGE_BITS >= 1 && MROS2_RTPS_NACK_RANGE_BITS <= 32,
              "NACK range must be 1..32 (one bitmap word)");
const uint32_t NACK_RANGE_BITS = MROS2_RTPS_NACK_RANGE_BITS;
// A Volatile Reliable reader may deliver DATA from a writer it has not matched
// yet (SEDP still in progress). Without a proxy it cannot NACK, so with strict
// ordering one lost sample blocks every later one until the match. 1: skip the
// gap before the match (reliable again once matched); 0: strict (original).
#ifndef MROS2_RTPS_PREMATCH_SKIP_GAPS
#define MROS2_RTPS_PREMATCH_SKIP_GAPS 1
#endif
const bool PREMATCH_SKIP_GAPS = MROS2_RTPS_PREMATCH_SKIP_GAPS != 0;
// Endpoint delete: after a writer is retired, wait this long for receive /
// send-pool / QoS-monitor calls already in flight before its slot is reset.
#ifndef MROS2_RTPS_ENDPOINT_DELETE_GRACE_MS
#define MROS2_RTPS_ENDPOINT_DELETE_GRACE_MS 100
#endif
const uint32_t ENDPOINT_DELETE_GRACE_MS = MROS2_RTPS_ENDPOINT_DELETE_GRACE_MS;
const uint8_t SPDP_CYCLECOUNT_HEARTBEAT =
    2; // skip x SPDP rounds before checking liveliness
const uint8_t SPDP_WRITER_PRIO = 24;
const uint8_t SPDP_MAX_NUMBER_FOUND_PARTICIPANTS = 5;
const uint8_t SPDP_MAX_NUM_LOCATORS = 5;
const Duration_t SPDP_DEFAULT_REMOTE_LEASE_DURATION = {
    12, 0
}; // Doubles as (a) the lease duration THIS node announces in its SPDP
// DATA(p) (see SPDPAgent) and (b) the fallback for remotes that omit one.
// Keep it short-but-safe: 12 s = 12 announcements at SPDP_RESEND_PERIOD_MS
// = 1000, so peers drop a rebooted node's ghost within ~12 s instead of
// holding stale reliable-stream state for 100 s.
const Duration_t SPDP_MAX_REMOTE_LEASE_DURATION = {
    180,
    0
}; // Absolute maximum lease duration, ignoring remote participant info

const Duration_t SPDP_LEASE_DURATION = {100, 0};

const int MAX_NUM_UDP_CONNECTIONS = 10;

const int THREAD_POOL_NUM_WRITERS = 1;
const int THREAD_POOL_NUM_READERS = 1;
const int THREAD_POOL_WRITER_PRIO = 24;
const int THREAD_POOL_READER_PRIO = 24;
const int THREAD_POOL_WORKLOAD_QUEUE_LENGTH = 20;
// ThreadSafeCircularBuffer exposes exactly its SIZE template capacity (it
// owns one additional sentinel slot internally). Reserve one coalesced retry
// for every local Writer, with no unexplained spare application slot.
const int THREAD_POOL_RETRY_QUEUE_LENGTH =
    NUM_STATEFUL_WRITERS + NUM_STATELESS_WRITERS;
static_assert(
    THREAD_POOL_RETRY_QUEUE_LENGTH ==
        NUM_STATEFUL_WRITERS + NUM_STATELESS_WRITERS,
    "retry queue must hold one claim for every configured Writer");
// DATA with ENTITYID_UNKNOWN does not carry a topic name. Keep speculative
// no-SEDP routing disabled by default; enable only for a controlled legacy
// setup with exactly one user Reader.
constexpr bool ALLOW_UNMATCHED_USER_READER_FALLBACK =
    MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK == 1;

constexpr int OVERALL_HEAP_SIZE =
    THREAD_POOL_NUM_WRITERS * THREAD_POOL_WRITER_STACKSIZE +
    THREAD_POOL_NUM_READERS * THREAD_POOL_READER_STACKSIZE +
    MAX_NUM_PARTICIPANTS * SPDP_WRITER_STACKSIZE +
    NUM_STATEFUL_WRITERS * HEARTBEAT_STACKSIZE;
} // namespace Config
} // namespace rtps

#endif // RTPS_CONFIG_H
