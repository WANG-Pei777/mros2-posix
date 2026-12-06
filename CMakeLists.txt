set(APL_CMAKE_VERSION 3.5.1)
cmake_minimum_required(VERSION ${APL_CMAKE_VERSION})

project(mros2-posix-project
  VERSION 1.0.0
  LANGUAGES CXX C
)

set(debug true)
set(CMAKE_C_FLAGS "-std=gnu99")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -g")
# Optimisation level, -DMROS2_OPT=Os for size measurements (default O0 as before)
set(MROS2_OPT "O0" CACHE STRING "compiler optimisation level")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -${MROS2_OPT}")
set(CMAKE_C_FLAGS  "${CMAKE_C_FLAGS} -Wall")
set(CMAKE_C_FLAGS  "${CMAKE_C_FLAGS} -Wunknown-pragmas")
set(CMAKE_C_FLAGS  "${CMAKE_C_FLAGS} -Wtrigraphs")
set(CMAKE_C_FLAGS  "${CMAKE_C_FLAGS} -Wimplicit-int")
# The QoS version of embeddedRTPS relies on C++20 (as ESP-IDF builds it)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -${MROS2_OPT}")

add_compile_definitions(OS_POSIX)
add_compile_definitions(osObjectsExternal)
add_compile_definitions(STM32F767xx)

message(STATUS "CMAKE_APPNAME=${CMAKE_APPNAME}")
set(MROS2_APPNAME ${CMAKE_APPNAME})

# CMSIS lib
add_subdirectory(cmsis-posix)

set(cmsis_DIR "${PROJECT_SOURCE_DIR}/cmsis-posix/public")
message(STATUS "cmsis_DIR=${cmsis_DIR}")
find_package(cmsis REQUIRED)

# LWIP lib
# lwIP heap: every received datagram is copied into it (pbuf_alloc PBUF_RAM)
# until the RTPS thread has handled it. The default (MEM_SIZE 10240 in
# lwipopts.h) overflows on bursts of ~1.2 KB datagrams, e.g. the SEDP of a
# Cyclone DDS host. -DLWIP_MEM_SIZE=N overrides it; unset = unchanged.
if(DEFINED LWIP_MEM_SIZE)
  add_compile_definitions(MEM_SIZE=${LWIP_MEM_SIZE})
endif()
add_subdirectory(lwip-posix)

set(lwip_DIR "${PROJECT_SOURCE_DIR}/lwip-posix/public")
message(STATUS "lwip_DIR=${lwip_DIR}")
find_package(lwip REQUIRED)

# mros2 & embeddedRTPS lib
set(mros2_DIR "${PROJECT_SOURCE_DIR}/mros2")
message(STATUS "mros2_DIR=${mros2_DIR}")
add_library(mros2 INTERFACE)

set(CMAKE_OS_POSIX true)
add_subdirectory(mros2)

# Application combines (CMSIS LWIP EmbeddedRTPS mROS2)
# A workspace's Filelists.cmake sets apl_SRCS and may also set apl_DEFS
# (compile definitions) and apl_INCS (include directories).
include(cmake/mros2_params.cmake)
set(apl_DEFS "")
set(apl_INCS "")
include(workspace/${MROS2_APPNAME}/Filelists.cmake) 
add_executable(mros2-posix
  ${apl_SRCS}
)
mros2_rtps_definitions(mros2_rtps_DEFS)
target_compile_definitions(mros2-posix PRIVATE ${mros2_rtps_DEFS} ${apl_DEFS})
message(STATUS "RTPS parameters: ${mros2_rtps_DEFS}")

target_include_directories(
  mros2-posix

  # CMSIS INCLUDES
  PRIVATE ${cmsis_DIR}/include

  # LWIP INCLUDES
  PRIVATE ${lwip_DIR}/include/posix
  PRIVATE ${lwip_DIR}/include/lwip
  PRIVATE ${lwip_DIR}/include/system

  # embeddedRTPS INCLUDES
  PRIVATE ${mros2_DIR}/include

  # mROS2 INCLUDES
  PRIVATE ${mros2_DIR}/include/mros2
  PRIVATE ${mros2_DIR}/include/mros2_msgs

  # rtps/config.h
  PRIVATE ${PROJECT_SOURCE_DIR}/include
  # app
  PRIVATE ${PROJECT_SOURCE_DIR}/workspace/${MROS2_APPNAME}
  PRIVATE ${PROJECT_SOURCE_DIR}/workspace/custom_msgs
  PRIVATE ${apl_INCS}
)

# C++ sources get platform/cmsis_cxx/cmsis_impl_types.h before cmsis-posix's
# own copy (same include guard), which defines true/false as macros.
target_compile_options(mros2-posix PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-include${PROJECT_SOURCE_DIR}/platform/cmsis_cxx/cmsis_impl_types.h>)
target_link_libraries(mros2-posix mros2 lwip cmsis pthread)
