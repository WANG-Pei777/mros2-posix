# Ported from mros2-esp32 workspace/qos_eval. The build parameters, their
# checks and the compile definitions are the same as in the ESP-IDF project;
# ESP-IDF calls are provided by platform/esp_compat.

mros2_define_uint_parameter(
  MROS2_QOS_HISTORY_DEPTH 5 1 255 "Runtime KEEP_LAST depth")
mros2_define_uint_parameter(
  MROS2_RTPS_HISTORY_CAPACITY 10 1 255 "Compile-time stateful RTPS history capacity")
mros2_define_uint_parameter(
  MROS2_RTPS_HEARTBEAT_PERIOD_MS 4000 1 65535 "Reliable writer heartbeat period")
mros2_define_uint_parameter(
  MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET 4 1 32
  "Requested sequence responses processed per ACKNACK")
mros2_define_uint_parameter(
  MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK 0 0 1
  "Legacy pre-SEDP sole-user-Reader fallback (0 fail closed, 1 enabled)")
mros2_define_uint_parameter(
  MROS2_QOS_RESOURCE_MAX_SAMPLES ${MROS2_RTPS_HISTORY_CAPACITY} 1 4294967295 "Publisher sample resource limit (at most the history capacity)")
mros2_define_uint_parameter(
  MROS2_QOS_RESOURCE_MAX_BYTES 12288 1 4294967295 "Publisher byte resource limit")

if(MROS2_QOS_HISTORY_DEPTH GREATER MROS2_RTPS_HISTORY_CAPACITY)
  message(FATAL_ERROR
    "MROS2_QOS_HISTORY_DEPTH (${MROS2_QOS_HISTORY_DEPTH}) must not exceed "
    "MROS2_RTPS_HISTORY_CAPACITY (${MROS2_RTPS_HISTORY_CAPACITY})")
endif()
if(MROS2_QOS_RESOURCE_MAX_SAMPLES GREATER MROS2_RTPS_HISTORY_CAPACITY)
  message(FATAL_ERROR
    "MROS2_QOS_RESOURCE_MAX_SAMPLES (${MROS2_QOS_RESOURCE_MAX_SAMPLES}) must "
    "not exceed MROS2_RTPS_HISTORY_CAPACITY (${MROS2_RTPS_HISTORY_CAPACITY})")
endif()

message(STATUS
  "mros2 mechanism controls: depth=${MROS2_QOS_HISTORY_DEPTH}, "
  "capacity=${MROS2_RTPS_HISTORY_CAPACITY}, "
  "heartbeat_ms=${MROS2_RTPS_HEARTBEAT_PERIOD_MS}, "
  "acknack_sequence_budget=${MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET}, "
  "unmatched_user_reader_fallback=${MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK}, "
  "max_samples=${MROS2_QOS_RESOURCE_MAX_SAMPLES}, "
  "max_bytes=${MROS2_QOS_RESOURCE_MAX_BYTES}")

list(APPEND apl_DEFS
  MROS2_QOS_HISTORY_DEPTH=${MROS2_QOS_HISTORY_DEPTH}
  MROS2_RTPS_HISTORY_CAPACITY=${MROS2_RTPS_HISTORY_CAPACITY}
  MROS2_RTPS_HEARTBEAT_PERIOD_MS=${MROS2_RTPS_HEARTBEAT_PERIOD_MS}
  MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET=${MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET}
  MROS2_QOS_RESOURCE_MAX_SAMPLES=${MROS2_QOS_RESOURCE_MAX_SAMPLES}
  MROS2_QOS_RESOURCE_MAX_BYTES=${MROS2_QOS_RESOURCE_MAX_BYTES})

if("$ENV{MROS2_QOS_FULL_RELIABLE_REPLY}" STREQUAL "1")
  list(APPEND apl_DEFS MROS2_QOS_FULL_RELIABLE_REPLY=1)
endif()

if("$ENV{MROS2_QOS_MODE}" STREQUAL "best_effort")
  list(APPEND apl_DEFS MROS2_QOS_BEST_EFFORT=1)
endif()

# The loss-tolerant variant (app_lossy.cpp) replaces app.cpp when
# MROS2_QOS_EVAL_LOSSY=ON; on ESP32 this was an edit of main/CMakeLists.txt.
option(MROS2_QOS_EVAL_LOSSY "Build the loss-tolerant qos_eval variant" OFF)
if(MROS2_QOS_EVAL_LOSSY)
  set(qos_eval_main app_lossy.cpp)
else()
  set(qos_eval_main app.cpp)
endif()

set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/${qos_eval_main}
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp
)
list(APPEND apl_INCS
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/include
)
