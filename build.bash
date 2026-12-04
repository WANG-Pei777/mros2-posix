#!/bin/bash

if [ $# -eq 0 ]
then
  echo "Usage: $0 {all|up|clean} appname [-DNAME=VALUE ...]"
  exit 1
fi

OPT=${1}
APPNAME=${2}
# remaining arguments are passed to cmake, e.g. -DMROS2_RTPS_HEARTBEAT_PERIOD_MS=100
CMAKE_EXTRA_ARGS=("${@:3}")

function clean_subdirectory()
{
  rm -rf ${1}/cmake_build
  rm -rf ${1}/public
}

if [ ${OPT} == "clean" ];
then
  echo "build operation is set to clean"
  rm -rf ./cmsis-posix/Third_Party/FreeRTOS
  rm -rf ./lwip-posix/Third_Party/STM32CubeF7
  clean_subdirectory cmsis-posix
  clean_subdirectory lwip-posix
  #clean_subdirectory mros2
  rm -rf cmake_build/
  echo "build clean is completed"
  exit 0
fi

if [ $# -lt 2 ]
then
  echo "Usage: $0 {all|up|clean} appname [-DNAME=VALUE ...]"
  exit 1
fi

if [ -d workspace/${APPNAME} ]
then
  :
else
  echo "ERROR: can not find appname=${APPNAME} on workspace/"
  exit 1
fi


if [ -d cmake_build ]
then
  :
else
  mkdir cmake_build
fi

# STM32CubeF7 moved the LwIP middleware into a submodule on master, so the
# URLs in lwip-posix/Third_Party/download.bash return 404. Fetch the same
# files from a fixed release first; download.bash skips existing files.
STM32CUBEF7_TAG="v1.17.0"
function prefetch_lwip_sysarch()
{
  local basedir=Middlewares/Third_Party/LwIP/system
  local dst=lwip-posix/Third_Party/STM32CubeF7/${basedir}
  local url=https://raw.githubusercontent.com/STMicroelectronics/STM32CubeF7/${STM32CUBEF7_TAG}/${basedir}
  if [ -f ${dst}/OS/sys_arch.c ]
  then
    return
  fi
  mkdir -p ${dst}/arch ${dst}/OS
  for f in cc.h cpu.h sys_arch.h
  do
    wget -q -O ${dst}/arch/${f} ${url}/arch/${f} || { echo "ERROR: failed to download ${f}"; exit 1; }
  done
  wget -q -O ${dst}/OS/sys_arch.c ${url}/OS/sys_arch.c || { echo "ERROR: failed to download sys_arch.c"; exit 1; }
}

function download_files()
{
  local dir=${1}
  cd ${dir}
  bash Third_Party/download.bash
  cd ..
}

function build_subdirectory()
{
  local dir=${1}/cmake_build
  if [ -d ${dir} ]
  then
    :
  else
    mkdir -p ${dir}
  fi
  cd ${dir}
  if [ $# -eq 1 ]
  then
    cmake ..
  else
    cmake .. -D ${2}
  fi
  make
  if [ -d ../public/include ]
  then
    :
  else
    make install
  fi
  cd ../..
}

# generate of header file for template functions of MsgType
function generate_template_functions()
{
	MROS2DIR=../mros2
	TEMPLATESGEN_FILE=${MROS2DIR}/mros2_header_generator/templates_generator.py

	echo "INFO: generate header file for template functions of MsgType"
	cd workspace
	python3 ${TEMPLATESGEN_FILE} --indir ${APPNAME} --outdir ${APPNAME}
	if [ $? -eq 0 ];
	then
	  echo "INFO: header fille for template function of ${APPNAME}'s MsgType is successfully generated"
	else
	  echo "ERROR: failed to generate header fille for template function of ${APPNAME}'s MsgType"
	  exit 1
	fi
	cd ..
}

if [ ${OPT} = "all" ]
then
  download_files cmsis-posix
  build_subdirectory cmsis-posix 
  prefetch_lwip_sysarch
  download_files lwip-posix 
  build_subdirectory lwip-posix 
  generate_template_functions
  #build_subdirectory mros2 CMAKE_OS_POSIX=true
  cd cmake_build
  cmake .. -D CMAKE_APPNAME=${APPNAME} "${CMAKE_EXTRA_ARGS[@]}"
  make
  cd ..
elif [ ${OPT} = "up" ]
then
  cd cmake_build
  cmake .. -D CMAKE_APPNAME=${APPNAME} "${CMAKE_EXTRA_ARGS[@]}"
  make
  cd ..
else
  echo "ERROR: wrong operation ${OPT}"
  exit 1
fi
