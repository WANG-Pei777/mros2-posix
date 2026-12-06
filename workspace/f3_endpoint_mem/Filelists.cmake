# Ported from mROS2-QoS-board workspace/f3_endpoint_mem (ESP32-S3).
# Heap per endpoint comes from esp_compat's heap accounting (mallinfo2 on POSIX).
mros2_define_uint_parameter(MROS2_RTPS_HISTORY_CAPACITY 40 1 255 "Stateful RTPS history")
mros2_define_uint_parameter(MROS2_RTPS_HEARTBEAT_PERIOD_MS 100 1 65535 "Writer heartbeat")
mros2_define_uint_parameter(MROS2_RTPS_LAZY_HB_THREAD 0 0 1 "1: HEARTBEAT task at the first sample")

list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5)
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp)
list(APPEND apl_INCS ${PROJECT_SOURCE_DIR}/platform/esp_compat/include)
