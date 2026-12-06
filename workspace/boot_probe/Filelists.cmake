# Start-up breakdown probe (RPi): same echo protocol as seven_qos_performance_pilot
# warm-up ('W' on /system_compare, echoed on /system_compare_reply), Reliable, 512 B.
mros2_define_uint_parameter(BOOT_WARMUP_MS 20 1 1000 "Warm-up publish period")
mros2_define_uint_parameter(MROS2_RTPS_HEARTBEAT_PERIOD_MS 100 1 65535 "Writer heartbeat")
mros2_define_uint_parameter(MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS 10 0 65535 "Event heartbeat")

list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5 BOOT_WARMUP_MS=${BOOT_WARMUP_MS})
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp)
list(APPEND apl_INCS ${PROJECT_SOURCE_DIR}/platform/esp_compat/include)
