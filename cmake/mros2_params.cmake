# Build parameters shared by the QoS workspaces (same names and ranges as
# mros2-esp32). Pass them to build.bash, e.g.
#   bash build.bash all qos_eval -DMROS2_RTPS_HEARTBEAT_PERIOD_MS=100

function(mros2_define_uint_parameter name default minimum maximum description)
  set(${name} "${default}" CACHE STRING "${description}")
  if(NOT "${${name}}" MATCHES "^[0-9]+$")
    message(FATAL_ERROR "${name} must be an unsigned integer, got '${${name}}'")
  endif()
  if(${${name}} LESS ${minimum} OR ${${name}} GREATER ${maximum})
    message(FATAL_ERROR
      "${name}=${${name}} is outside the supported range ${minimum}..${maximum}")
  endif()
endfunction()

# RTPS parameters read by include/rtps/config.h. They are only added to the
# build when set, so config.h keeps its own defaults otherwise.
set(MROS2_RTPS_PARAMETERS
  MROS2_RTPS_HISTORY_CAPACITY
  MROS2_RTPS_STATELESS_HISTORY_CAPACITY
  MROS2_RTPS_HEARTBEAT_PERIOD_MS
  MROS2_RTPS_ACKNACK_SEQUENCE_RESPONSE_BUDGET
  MROS2_QOS_MONITOR_PERIOD_MS
  MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK
  # F-series (board-f1f2) parameters
  MROS2_RTPS_EVENT_HEARTBEAT_DELAY_MS
  MROS2_RTPS_EVENT_HEARTBEAT_ADAPTIVE
  MROS2_RTPS_EVENT_HEARTBEAT_GATE_MS
  MROS2_RTPS_SEDP_CONFIRM_HB
  MROS2_RTPS_SPDP_FIRST
  MROS2_RTPS_ACKNACK_CONTINUE_HB
  MROS2_RTPS_REQUEST_SOLICIT_WINDOW_MS
  MROS2_RTPS_REQUEST_SOLICIT_PERIOD_MS
  MROS2_INIT_POLL_MS
  MROS2_FORCE_LIFESPAN_MS
  MROS2_GIVEUP_DEADLINE_MS
  MROS2_GIVEUP_BELOW_PERMILLE
  MROS2_HAZARDBEAT_MODEL
  MROS2_RTPS_HAZARDBEAT
  MROS2_RTPS_DBH
  MROS2_RTPS_DBH_TAU_MS
  MROS2_RTPS_DBH_WAIT_MS
  MROS2_RTPS_DBH_REPAIR_MS
  MROS2_RTPS_DBH_LC_WINDOW_MS
  MROS2_RTPS_DBH_LC_GAP_MS
  MROS2_RTPS_DBH_LC_MIN_MS
  MROS2_RTPS_LAZY_HB_THREAD
  MROS2_RTPS_HB_IDLE_STOP_MS
  MROS2_RTPS_NUM_STATELESS_WRITERS
  MROS2_RTPS_NUM_STATEFUL_WRITERS
  MROS2_RTPS_NUM_WRITERS_PER_PARTICIPANT
  MROS2_RTPS_MAX_TYPENAME_LENGTH
  MROS2_RTPS_MAX_TOPICNAME_LENGTH
  MROS2_RTPS_DOMAIN_ID
  MROS2_PRIORITY_SEND
  MROS2_OP_PROFILE
  MROS2_TX_TRACE
  MROS2_CLIENT_MAX_PENDING
  MROS2_ROLE_RESULTS
  MROS2_RTPS_MAX_UNMATCHED_REMOTE_WRITERS
  MROS2_RTPS_MAX_UNMATCHED_REMOTE_READERS
  MROS2_RTPS_SEDP_REFRESH_COUNT
  MROS2_RTPS_SEDP_REFRESH_DELAY_MS
  MROS2_RTPS_NACK_RANGE_BITS
  MROS2_RTPS_PREMATCH_SKIP_GAPS
  MROS2_RTPS_ENDPOINT_DELETE_GRACE_MS)

function(mros2_rtps_definitions out)
  set(defs "")
  foreach(name IN LISTS MROS2_RTPS_PARAMETERS)
    if(DEFINED ${name} AND NOT "${${name}}" STREQUAL "")
      if(NOT "${${name}}" MATCHES "^[0-9]+$")
        message(FATAL_ERROR "${name} must be an unsigned integer, got '${${name}}'")
      endif()
      list(APPEND defs "${name}=${${name}}")
    endif()
  endforeach()
  set(${out} "${defs}" PARENT_SCOPE)
endfunction()
