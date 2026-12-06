# Array message echo for standard ROS 2 array types; see app.cpp.
set(ARRAY_EVAL_IP "" CACHE STRING "netif IP override")
mros2_define_uint_parameter(MROS2_RTPS_NUM_STATEFUL_WRITERS 12 1 64 "Reliable writers")
list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5 MROS2_RTPS_NUM_STATEFUL_READERS=10)
if(NOT "${ARRAY_EVAL_IP}" STREQUAL "")
  list(APPEND apl_DEFS NETIF_IPADDR="${ARRAY_EVAL_IP}")
endif()
set(apl_SRCS ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp)
