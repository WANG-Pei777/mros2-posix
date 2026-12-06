# Ported from mROS2-QoS-board workspace/f3_role_switch (ESP32-S3).
#   -DF3B_ROLES=2|4|8  -DF3B_PERIOD_MS=20|100  -DF3B_MODE=0 (prematched) | 1 (lazy_keep) | 2 (prefetch)
mros2_define_uint_parameter(F3B_ROLES 4 2 8 "Number of roles (topics)")
mros2_define_uint_parameter(F3B_PERIOD_MS 100 1 1000 "Publish period")
mros2_define_uint_parameter(F3B_MODE 0 0 4 "0 prematched, 1 lazy_keep, 2 prefetch, 3 prefetch + K slots LRU, 4 LAPEP")
mros2_define_uint_parameter(F3B_SLOTS 2 2 8 "mode 3: max live publishers (LRU delete)")
mros2_define_uint_parameter(F3B_PREFETCH_MS 1000 0 60000 "prefetch: create the next role this early")
mros2_define_uint_parameter(F3B_SWITCHES 8 1 255 "Role switches per run")
mros2_define_uint_parameter(F3B_SEQ 0 0 1 "Role sequence: 0 cycle, 1 Markov")
mros2_define_uint_parameter(F3B_SEQ_P 80 0 100 "Markov: % to the preferred successor")
mros2_define_uint_parameter(F3B_SEED 1 0 65535 "Markov sequence seed")
mros2_define_uint_parameter(F3B_LAPEP_V 1 1 2 "LAPEP version: 1 one-step, 2 two-step + recency + margin")
mros2_define_uint_parameter(F3B_CONFIRM_MS 0 0 1000 "hold a new role's first sample until the host acknowledged its SEDP announcement (max wait, 0 = off)")
mros2_define_uint_parameter(F3B_PREDICT 0 0 2 "prefetch predictor: 0 cycle, 1 online Markov, 2 oracle")
mros2_define_uint_parameter(F3B_SWITCH_MS 3000 100 60000 "Time between switches")
mros2_define_uint_parameter(MROS2_RTPS_HISTORY_CAPACITY 40 1 255 "Stateful RTPS history")
mros2_define_uint_parameter(MROS2_RTPS_HEARTBEAT_PERIOD_MS 100 1 65535 "Writer heartbeat")
mros2_define_uint_parameter(MROS2_RTPS_NUM_STATELESS_WRITERS 8 4 16 "Best Effort writers")

list(APPEND apl_DEFS MROS2_LOG_MIN_SEVERITY=5
  F3B_ROLES=${F3B_ROLES} F3B_PERIOD_MS=${F3B_PERIOD_MS} F3B_MODE=${F3B_MODE}
  F3B_PREFETCH_MS=${F3B_PREFETCH_MS}
  F3B_SLOTS=${F3B_SLOTS} F3B_SEQ=${F3B_SEQ} F3B_SEQ_P=${F3B_SEQ_P} F3B_SEED=${F3B_SEED} F3B_PREDICT=${F3B_PREDICT} F3B_LAPEP_V=${F3B_LAPEP_V} F3B_CONFIRM_MS=${F3B_CONFIRM_MS}
  F3B_SWITCHES=${F3B_SWITCHES} F3B_SWITCH_MS=${F3B_SWITCH_MS})
set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp)
list(APPEND apl_INCS ${PROJECT_SOURCE_DIR}/platform/esp_compat/include)
