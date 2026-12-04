# Ported from mros2-esp32 workspace/seven_qos_compatibility. The build parameters, their
# checks and the compile definitions are the same as in the ESP-IDF project;
# ESP-IDF calls are provided by platform/esp_compat.

set(MROS2_QOS_CASE_ID "unbound" CACHE STRING "Seven-QoS compatibility case ID")
set(MROS2_QOS_BOARD_ROLE "publisher" CACHE STRING "Board endpoint role")
set(MROS2_QOS_RELIABILITY "reliable" CACHE STRING "Board reliability")
set(MROS2_QOS_DURABILITY "volatile" CACHE STRING "Board durability")
set(MROS2_QOS_DEADLINE_MS 0 CACHE STRING "Board deadline in milliseconds")
set(MROS2_QOS_LIVELINESS_LEASE_MS 0 CACHE STRING "Board liveliness lease in milliseconds")
set(MROS2_QOS_EXPECTED_MATCH 0 CACHE STRING "Expected endpoint match")
set(MROS2_QOS_WAIT_MS 20000 CACHE STRING "Endpoint wait timeout")
set(MROS2_QOS_POST_MATCH_MS 5000 CACHE STRING "Post-match hold")
set(MROS2_QOS_MESSAGE_COUNT 10 CACHE STRING "Application message count")
set(MROS2_QOS_PERIOD_MS 100 CACHE STRING "Application publish period")
set(MROS2_RTPS_HISTORY_CAPACITY 10 CACHE STRING "RTPS history capacity")
set(MROS2_RTPS_HEARTBEAT_PERIOD_MS 4000 CACHE STRING "Reliable writer heartbeat")

list(APPEND apl_DEFS
  MROS2_QOS_CASE_ID=${MROS2_QOS_CASE_ID}
  MROS2_QOS_BOARD_ROLE=${MROS2_QOS_BOARD_ROLE}
  MROS2_QOS_RELIABILITY=${MROS2_QOS_RELIABILITY}
  MROS2_QOS_DURABILITY=${MROS2_QOS_DURABILITY}
  MROS2_QOS_DEADLINE_MS=${MROS2_QOS_DEADLINE_MS}
  MROS2_QOS_LIVELINESS_LEASE_MS=${MROS2_QOS_LIVELINESS_LEASE_MS}
  MROS2_QOS_EXPECTED_MATCH=${MROS2_QOS_EXPECTED_MATCH}
  MROS2_QOS_WAIT_MS=${MROS2_QOS_WAIT_MS}
  MROS2_QOS_POST_MATCH_MS=${MROS2_QOS_POST_MATCH_MS}
  MROS2_QOS_MESSAGE_COUNT=${MROS2_QOS_MESSAGE_COUNT}
  MROS2_QOS_PERIOD_MS=${MROS2_QOS_PERIOD_MS}
  MROS2_RTPS_HISTORY_CAPACITY=${MROS2_RTPS_HISTORY_CAPACITY}
  MROS2_RTPS_HEARTBEAT_PERIOD_MS=${MROS2_RTPS_HEARTBEAT_PERIOD_MS}
)

set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp
)
list(APPEND apl_INCS
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/include
)
