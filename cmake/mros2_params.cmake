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
  MROS2_ALLOW_UNMATCHED_USER_READER_FALLBACK)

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
