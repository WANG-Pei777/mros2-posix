# Ported from mROS2-QoS-board workspace/f3_priority (ESP32-S3).
#   -DMROS2_PRIORITY_SEND=0|1  FIFO vs priority send queue
# The fixed Wi-Fi TX rate of the ESP32 build has no POSIX equivalent (code -1).
mros2_define_uint_parameter(MROS2_PRIORITY_SEND 0 0 1 "Priority send queue")
mros2_define_uint_parameter(F3P_DURATION_S 60 5 3600 "Measured publishing time")
mros2_define_uint_parameter(F3P_REPORT_PERIOD_S 5 1 60 "Status line period")
mros2_define_uint_parameter(MROS2_RTPS_NUM_STATELESS_WRITERS 6 4 16 "Best Effort writers (SPDP uses one)")
mros2_define_uint_parameter(MROS2_RTPS_HISTORY_CAPACITY 40 1 255 "Stateful RTPS history")
mros2_define_uint_parameter(MROS2_RTPS_HEARTBEAT_PERIOD_MS 100 1 65535 "Writer heartbeat")

list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5
  F3P_DURATION_S=${F3P_DURATION_S} F3P_REPORT_PERIOD_S=${F3P_REPORT_PERIOD_S}
  F3P_TX_RATE_CODE=-1)
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp)
list(APPEND apl_INCS ${PROJECT_SOURCE_DIR}/platform/esp_compat/include)
