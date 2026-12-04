# Ported from mros2-esp32 workspace/step8b_transient_bidirectional. The build parameters, their
# checks and the compile definitions are the same as in the ESP-IDF project;
# ESP-IDF calls are provided by platform/esp_compat.



set(apl_SRCS
  ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}/app.cpp
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/esp_compat.cpp
)
list(APPEND apl_INCS
  ${PROJECT_SOURCE_DIR}/platform/esp_compat/include
)
