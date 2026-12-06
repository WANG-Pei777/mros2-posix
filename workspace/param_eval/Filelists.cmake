# ROS 2 parameters on mros2 (agent-free): rcl_interfaces services,
# rt/parameter_events and ros_discovery_info. See mros2/parameters.h.
#   -DPARAM_EVAL_EXTRA=N        N extra integer parameters "extra.pNNN" (scaling)
#   -DMROS2_PARAM_FULL=0|1      3 or 6 services
#   -DMROS2_PARAM_EVENTS=0|1    rt/parameter_events
#   -DMROS2_GRAPH_INFO=0|1      ros_discovery_info
#   -DPARAM_EVAL_ENABLE=0       same binary layout without the parameter server (baseline)
#   -DPARAM_EVAL_IP=a.b.c.d     netif address (host tests: 10.77.0.1 on the dummy mr0)
mros2_define_uint_parameter(PARAM_EVAL_EXTRA 0 0 512 "Extra integer parameters")
mros2_define_uint_parameter(PARAM_EVAL_ENABLE 1 0 1 "Start the parameter server")
mros2_define_uint_parameter(MROS2_PARAM_FULL 1 0 1 "All six parameter services")
mros2_define_uint_parameter(MROS2_PARAM_EVENTS 1 0 1 "Publish rt/parameter_events")
mros2_define_uint_parameter(MROS2_GRAPH_INFO 1 0 1 "Publish ros_discovery_info")
mros2_define_uint_parameter(MROS2_PARAM_MAX_SEQ 64 1 4096 "Max sequence length on decode")
mros2_define_uint_parameter(MROS2_SERVICE_MAX_SAMPLE_SIZE 4096 256 65536 "Largest request/reply")
mros2_define_uint_parameter(PARAM_EVAL_STAT_S 5 1 3600 "Status line period")
mros2_define_uint_parameter(MROS2_SERVICE_HOLD_REPLIES 0 0 64 "Replies held until the client Reader matches (0 = off)")
mros2_define_uint_parameter(MROS2_SERVICE_HOLD_MS 5000 100 60000 "Hold time of a held reply")
set(PARAM_EVAL_IP "" CACHE STRING "netif IP override")
# RTPS limits the six services need (also applied to the baseline build, so
# that the parameter server's own cost and the limits' cost can be separated).
mros2_define_uint_parameter(MROS2_RTPS_MAX_TOPICNAME_LENGTH 64 40 255 "Topic name buffer")
mros2_define_uint_parameter(MROS2_RTPS_NUM_STATEFUL_WRITERS 12 1 64 "Reliable writers")
mros2_define_uint_parameter(PARAM_EVAL_SF_READERS 10 1 64 "Reliable readers")

math(EXPR _param_max "16 + ${PARAM_EVAL_EXTRA}")
list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5
  MROS2_ENABLE_PARAMETERS=${PARAM_EVAL_ENABLE}
  MROS2_RTPS_NUM_STATEFUL_READERS=${PARAM_EVAL_SF_READERS}
  MROS2_MAX_SERVICES=8
  MROS2_PARAM_MAX_PARAMETERS=${_param_max}
  MROS2_PARAM_FULL=${MROS2_PARAM_FULL}
  MROS2_PARAM_EVENTS=${MROS2_PARAM_EVENTS}
  MROS2_GRAPH_INFO=${MROS2_GRAPH_INFO}
  MROS2_PARAM_MAX_SEQ=${MROS2_PARAM_MAX_SEQ}
  MROS2_SERVICE_MAX_SAMPLE_SIZE=${MROS2_SERVICE_MAX_SAMPLE_SIZE}
  MROS2_SERVICE_HOLD_REPLIES=${MROS2_SERVICE_HOLD_REPLIES}
  MROS2_SERVICE_HOLD_MS=${MROS2_SERVICE_HOLD_MS}
  PARAM_EVAL_EXTRA=${PARAM_EVAL_EXTRA}
  PARAM_EVAL_ENABLE=${PARAM_EVAL_ENABLE}
  PARAM_EVAL_STAT_S=${PARAM_EVAL_STAT_S})
if(NOT "${PARAM_EVAL_IP}" STREQUAL "")
  list(APPEND apl_DEFS NETIF_IPADDR="${PARAM_EVAL_IP}")
endif()
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp)
