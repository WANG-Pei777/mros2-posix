# Ported from mROS2-QoS-board workspace/f2_service_eval (ESP32-S3).
#   -DF2_EVAL_ROLE=0  board is the service server, the host runs f2_client
#   -DF2_EVAL_ROLE=1  board is the service client, the host runs f2_server
#   -DF2_EVAL_SRV=0|1|2  std_srvs/Trigger, std_srvs/SetBool, example_interfaces/AddTwoInts
mros2_define_uint_parameter(F2_EVAL_ROLE 0 0 1 "0 service server, 1 service client")
mros2_define_uint_parameter(F2_EVAL_SRV 0 0 2 "0 Trigger, 1 SetBool, 2 AddTwoInts")
mros2_define_uint_parameter(F2_EVAL_CALLS 300 1 1000 "Client calls per run")
mros2_define_uint_parameter(F2_EVAL_PERIOD_MS 100 1 10000 "Client call period")
mros2_define_uint_parameter(F2_EVAL_TIMEOUT_MS 2000 1 60000 "Client call timeout")
mros2_define_uint_parameter(F2_EVAL_SETTLE_MS 2000 0 60000 "Client wait after match before the first call")
mros2_define_uint_parameter(F2_EVAL_CONFIRM_MS 0 0 60000 "Client: max wait for remote confirmation (0 off)")
mros2_define_uint_parameter(F2_EVAL_REPORT_PERIOD_S 5 1 3600 "Server status line period")
mros2_define_uint_parameter(MROS2_CLIENT_MAX_PENDING 16 1 64 "Outstanding client calls")
mros2_define_uint_parameter(MROS2_RTPS_HISTORY_CAPACITY 40 1 255 "Stateful RTPS history")
mros2_define_uint_parameter(MROS2_RTPS_HEARTBEAT_PERIOD_MS 100 1 65535 "Writer heartbeat")
mros2_define_uint_parameter(MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS 0 0 65535 "Event heartbeat")
mros2_define_uint_parameter(MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET 4 1 32 "ACKNACK budget")
mros2_define_uint_parameter(MROS2_RTPS_MAX_TYPENAME_LENGTH 64 40 255 "Type name buffer")

list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5
  F2_EVAL_ROLE=${F2_EVAL_ROLE} F2_EVAL_SRV=${F2_EVAL_SRV}
  F2_EVAL_CALLS=${F2_EVAL_CALLS} F2_EVAL_PERIOD_MS=${F2_EVAL_PERIOD_MS}
  F2_EVAL_TIMEOUT_MS=${F2_EVAL_TIMEOUT_MS}
  F2_EVAL_SETTLE_MS=${F2_EVAL_SETTLE_MS} F2_EVAL_CONFIRM_MS=${F2_EVAL_CONFIRM_MS}
  F2_EVAL_REPORT_PERIOD_S=${F2_EVAL_REPORT_PERIOD_S})
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp
  ${PROJECT_SOURCE_DIR}/platform/benchmark_telemetry/benchmark_telemetry.cpp
  ${PROJECT_SOURCE_DIR}/platform/benchmark_telemetry/benchmark_cpu_idle.cpp)
list(APPEND apl_INCS
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/include
  ${PROJECT_SOURCE_DIR}/platform/benchmark_telemetry/include)
