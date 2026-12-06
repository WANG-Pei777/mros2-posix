# C3 G1a multi-topic interference test (see app.cpp header).
mros2_define_uint_parameter(C3_CTRL_HZ 100 1 1000 "Control topic rate")
mros2_define_uint_parameter(C3_CTRL_BYTES 64 32 1024 "Control payload")
mros2_define_uint_parameter(C3_BULK 1 0 1 "Bulk topic on")
mros2_define_uint_parameter(C3_BULK_BYTES 4000 100 4000 "Bulk sample size")
mros2_define_uint_parameter(C3_BULK_BURST 5 1 40 "Bulk samples per period")
mros2_define_uint_parameter(C3_BULK_PERIOD_MS 100 10 10000 "Bulk period")
mros2_define_uint_parameter(C3_BULK_BE 0 0 1 "Bulk Best Effort")
mros2_define_uint_parameter(C3_BULK_LIFESPAN_MS 0 0 100000 "Bulk Lifespan (0 = off)")
mros2_define_uint_parameter(C3_DURATION_S 60 5 3600 "Publishing time")
mros2_define_uint_parameter(C3_BULK_GATE 0 0 3 "Bulk admission: 0 none, 1 ACK per sample, 2 ACK per burst, 3 deadline window")
mros2_define_uint_parameter(C3_GATE_BUDGET_MS 35 1 1000 "Deadline-window queueing budget")
mros2_define_uint_parameter(MROS2_RTPS_HISTORY_CAPACITY 40 1 255 "Stateful RTPS history (control depth 40)")
set(C3_IP "" CACHE STRING "netif IP override (host tests)")
list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5
  C3_CTRL_HZ=${C3_CTRL_HZ} C3_CTRL_BYTES=${C3_CTRL_BYTES} C3_BULK=${C3_BULK}
  C3_BULK_BYTES=${C3_BULK_BYTES} C3_BULK_BURST=${C3_BULK_BURST} C3_BULK_PERIOD_MS=${C3_BULK_PERIOD_MS}
  C3_BULK_BE=${C3_BULK_BE} C3_BULK_LIFESPAN_MS=${C3_BULK_LIFESPAN_MS} C3_DURATION_S=${C3_DURATION_S}
  C3_BULK_GATE=${C3_BULK_GATE} C3_GATE_BUDGET_MS=${C3_GATE_BUDGET_MS})
if(NOT "${C3_IP}" STREQUAL "")
  list(APPEND apl_DEFS NETIF_IPADDR="${C3_IP}")
endif()
set(apl_SRCS ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp)
