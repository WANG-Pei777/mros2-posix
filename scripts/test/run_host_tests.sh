#!/usr/bin/env bash
#
# Host-side unit tests for the QoS extension (ported from mros2-esp32).
# Needs only a C++17 compiler; no ROS 2 or network. Every test compiles the same headers
# the firmware uses, with small stubs under tests/stubs replacing lwIP.
#
#   ./scripts/test/run_host_tests.sh          # run everything
#   ./scripts/test/run_host_tests.sh qos      # run tests whose name contains "qos"
#
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${ROOT}/build/host_tests"
FILTER="${1:-}"
CXX="${CXX:-g++}"
mkdir -p "${OUT}"

# cmsis-posix/public/include is installed by build.bash (it also fetches
# cmsis_os2.h); the tests that include mros2.h or esp_compat need it.
if [[ ! -f "${ROOT}/cmsis-posix/public/include/cmsis_os2.h" ]]; then
  echo "cmsis-posix/public/include is missing: run 'bash build.bash all echoback_string' once first" >&2
  exit 1
fi

RTPS_INC=(-I"${ROOT}/mros2/embeddedRTPS/include" -I"${ROOT}/tests/stubs")
PLATFORM_INC=(-I"${ROOT}/include" -I"${ROOT}/mros2/include" -include "${ROOT}/platform/cmsis_cxx/cmsis_impl_types.h" -I"${ROOT}/cmsis-posix/public/include" -I"${ROOT}/mros2/embeddedRTPS/thirdparty/Micro-CDR/include")
OVERRIDE=(-include "${ROOT}/tests/stubs/udp_driver_override.h")

pass=0
fail=0
skipped=0

# run NAME [compiler args...]
run() {
  local name="$1"; shift
  if [[ -n "${FILTER}" && "${name}" != *"${FILTER}"* ]]; then
    skipped=$((skipped + 1)); return
  fi
  local bin="${OUT}/${name}"
  if ! "${CXX}" -std=c++17 -pthread -w "$@" -o "${bin}" 2>"${bin}.build.log"; then
    echo "[BUILD FAIL] ${name} (see ${bin}.build.log)"
    grep -m 10 -E 'error|undefined reference' "${bin}.build.log" | sed 's/^/    /'
    fail=$((fail + 1)); return
  fi
  if "${bin}" >"${bin}.log" 2>&1; then
    echo "[PASS] ${name}: $(grep -m1 -E 'passed|Results' "${bin}.log" || echo ok)"
    pass=$((pass + 1))
  else
    echo "[FAIL] ${name} (see ${bin}.log)"
    grep -E '\[FAIL\]' "${bin}.log" | head -5
    fail=$((fail + 1))
  fi
}

T="${ROOT}/tests"
run test_qos                     -I"${ROOT}/mros2/include" -I"${ROOT}/tests/stubs" "${T}/test_qos.cpp"
run test_qos_compatibility       "${RTPS_INC[@]}" "${T}/test_qos_compatibility.cpp"
# C++14 on purpose (a later -std wins): the decoder selection must not need
# C++17, and an Image and a legacy header subscription must both compile.
run test_message_decode          -std=c++14 -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/mros2_msgs" "${T}/test_message_decode.cpp"
run test_callback_gate           -I"${ROOT}/mros2/include" "${T}/test_callback_gate.cpp"
run test_serialized_sample       -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/mros2_msgs" "${T}/test_serialized_sample.cpp"
run test_bundled_serializers     -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/mros2_msgs" -I"${T}/support" "${T}/test_bundled_serializers.cpp"
# Headers generated from tests/msg_fixtures with the current generator.
GEN="${OUT}/generated"
rm -rf "${GEN}" && mkdir -p "${GEN}" && cp -R "${T}/msg_fixtures/." "${GEN}/"
generated=1
for fixture in StringFixture SizeFixture NestedFixture KindsFixture NamesFixture LiarOuter; do
  if ! (cd "${GEN}" && python3 "${ROOT}/mros2/mros2_header_generator/header_generator.py" \
        "mros2_test_msgs/msg/${fixture}.msg") >>"${OUT}/generate_fixture.log" 2>&1; then
    generated=0
  fi
done
rm -f "${GEN}/mros2_test_msgs/msg/liar_inner.hpp"
if [[ ${generated} -eq 1 ]]; then
  run test_generated_strings     -I"${GEN}" "${T}/test_generated_strings.cpp"
  run test_generated_size        -I"${GEN}" -I"${ROOT}/mros2/include" -I"${T}/support" "${T}/test_generated_size.cpp"
  # liar_stubs replaces the generated nested header. A quoted include finds a
  # header next to the including one first, so the generated one is removed.
  run test_nested_liar           -I"${T}/liar_stubs" -I"${GEN}" -I"${ROOT}/mros2/include" "${T}/test_nested_liar.cpp"
else
  echo "[BUILD FAIL] generated message tests: header generation failed (see ${OUT}/generate_fixture.log)"
  fail=$((fail + 1))
fi
run test_qos_time                "${RTPS_INC[@]}" "${T}/test_qos_time.cpp"
run test_resource_limits         "${RTPS_INC[@]}" "${T}/test_resource_limits.cpp"
run test_lifespan                "${RTPS_INC[@]}" "${T}/test_lifespan.cpp"
run test_deadline_timer          "${RTPS_INC[@]}" "${T}/test_deadline_timer.cpp"
run test_liveliness_state        "${RTPS_INC[@]}" "${T}/test_liveliness_state.cpp"
run test_reliability_state       "${RTPS_INC[@]}" "${T}/test_reliability_state.cpp"
run test_reader_sequence         "${OVERRIDE[@]}" "${PLATFORM_INC[@]}" "${RTPS_INC[@]}" "${T}/test_reader_sequence.cpp"
run test_simple_history_cache    -I"${ROOT}/tests/history_stubs" "${RTPS_INC[@]}" -I"${ROOT}/include" "${T}/test_simple_history_cache.cpp"
run test_data_fragment_reassembly "${RTPS_INC[@]}" "${T}/test_data_fragment_reassembly.cpp" "${ROOT}/mros2/embeddedRTPS/src/messages/MessageTypes.cpp"
run test_fragmentation_capability "${RTPS_INC[@]}" "${T}/test_fragmentation_capability.cpp"
run test_rtps_messages           "${RTPS_INC[@]}" "${PLATFORM_INC[@]}" "${T}/test_rtps_messages.cpp"
run test_participant_message     "${RTPS_INC[@]}" "${PLATFORM_INC[@]}" "${T}/test_participant_message.cpp"
run test_endpoint_disposal      "${RTPS_INC[@]}" "${PLATFORM_INC[@]}" "${T}/test_endpoint_disposal.cpp"
run test_sequence_number_set    "${RTPS_INC[@]}" "${PLATFORM_INC[@]}" "${T}/test_sequence_number_set.cpp" "${ROOT}/mros2/embeddedRTPS/src/messages/MessageTypes.cpp"
run test_thread_utils           -I"${ROOT}/tests/thread_stubs" -I"${ROOT}/mros2/embeddedRTPS/include" "${T}/test_thread_utils.cpp"
run test_thread_utils_cmsis     -DOS_IS_FREERTOS -I"${ROOT}/tests/thread_stubs" -I"${ROOT}/mros2/embeddedRTPS/include" "${T}/test_thread_utils.cpp"
run test_thread_utils_freertos  -DOS_IS_FREERTOS -DTEST_REAL_FREERTOS -I"${ROOT}/tests/thread_stubs" -I"${ROOT}/mros2/embeddedRTPS/include" "${T}/test_thread_utils.cpp"
MC="${ROOT}/mros2/embeddedRTPS/thirdparty/Micro-CDR"
run test_topic_data_roundtrip     "${OVERRIDE[@]}" "${PLATFORM_INC[@]}" "${RTPS_INC[@]}" -I"${MC}/src/c" "${T}/test_topic_data_roundtrip.cpp" \
    "${ROOT}/mros2/embeddedRTPS/src/discovery/TopicData.cpp" "${ROOT}/mros2/embeddedRTPS/src/messages/MessageTypes.cpp" \
    "${MC}/src/c/common.c" "${MC}/src/c/types/basic.c" "${MC}/src/c/types/array.c" "${MC}/src/c/types/string.c" "${MC}/src/c/types/sequence.c"
# Real Participant, SEDPAgent and SPDPAgent sources against lwip-posix headers;
# the test supplies the lwIP and CMSIS functions they call.
E="${ROOT}/mros2/embeddedRTPS/src"
LWIP_INC=(-I"${ROOT}/lwip-posix/public/include/posix" -I"${ROOT}/lwip-posix/public/include/lwip" -I"${ROOT}/lwip-posix/public/include/system")
# Static-peer discovery stays off even when a local config_local.h turns it
# on: the test covers discovery cleanup and links no UDP send path.
run test_discovery_cleanup      -DOS_POSIX -DRTPS_STATIC_PEER_DISCOVERY=0 -include "${ROOT}/platform/cmsis_cxx/cmsis_impl_types.h" -I"${ROOT}/cmsis-posix/public/include" "${LWIP_INC[@]}" \
    -I"${ROOT}/include" -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/embeddedRTPS/include" -I"${MC}/include" -I"${MC}/src/c" "${T}/test_discovery_cleanup.cpp" \
    "${E}/entities/Participant.cpp" "${E}/discovery/SEDPAgent.cpp" "${E}/discovery/SPDPAgent.cpp" "${E}/discovery/ParticipantProxyData.cpp" \
    "${E}/discovery/TopicData.cpp" "${E}/messages/MessageReceiver.cpp" "${E}/messages/MessageTypes.cpp" \
    "${MC}/src/c/common.c" "${MC}/src/c/types/basic.c" "${MC}/src/c/types/array.c" "${MC}/src/c/types/string.c" "${MC}/src/c/types/sequence.c"
# Real Domain, ThreadPool and UdpDriver as well: the test runs the tasks on
# std::thread, can make their creation fail, and captures every datagram.
RTPS_HOST=(-DOS_POSIX -include "${ROOT}/platform/cmsis_cxx/cmsis_impl_types.h" -I"${ROOT}/cmsis-posix/public/include" "${LWIP_INC[@]}" \
    -I"${ROOT}/include" -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/mros2_msgs" -I"${ROOT}/mros2/embeddedRTPS/include" -I"${MC}/include" -I"${MC}/src/c" -I"${T}/support" \
    "${T}/support/host_lwip.cpp" \
    "${E}"/entities/*.cpp "${E}"/discovery/*.cpp "${E}"/messages/*.cpp "${E}/ThreadPool.cpp" "${E}/communication/UdpDriver.cpp" "${E}/storages/PBufWrapper.cpp" \
    "${MC}/src/c/common.c" "${MC}/src/c/types/basic.c" "${MC}/src/c/types/array.c" "${MC}/src/c/types/string.c" "${MC}/src/c/types/sequence.c")
run test_domain_lifecycle       "${RTPS_HOST[@]}" "${T}/test_domain_lifecycle.cpp"
run test_source_timestamp       "${RTPS_HOST[@]}" "${T}/test_source_timestamp.cpp"
# The real mros2.cpp on the same host lwIP: shutdown() with two active
# subscriptions, a running callback, QoS events and publishers.
run test_mros2_shutdown         "${RTPS_HOST[@]}" -I"${T}/mros2_shutdown" "${ROOT}/mros2/src/mros2.cpp" "${T}/test_mros2_shutdown.cpp"
run test_benchmark_telemetry_math -I"${ROOT}/platform/benchmark_telemetry/include" "${T}/test_benchmark_telemetry_math.cpp"
run test_depth_only_overloads   -I"${T}/depth_overload_stubs" -I"${ROOT}/mros2/include" -I"${ROOT}/mros2/embeddedRTPS/include" -I"${ROOT}/tests/stubs" -include "${ROOT}/platform/cmsis_cxx/cmsis_impl_types.h" -I"${ROOT}/cmsis-posix/public/include" -I"${ROOT}/include" "${T}/test_depth_only_overloads.cpp"

run test_esp_compat             -I"${ROOT}/platform/esp_compat/include" -I"${ROOT}/mros2/include/mros2" -include "${ROOT}/platform/cmsis_cxx/cmsis_impl_types.h" -I"${ROOT}/cmsis-posix/public/include" \
    "${T}/test_esp_compat.cpp" "${ROOT}/platform/esp_compat/esp_compat.cpp" -DMROS2_POSIX_ESP_COMPAT_NO_MAIN

echo
echo "host tests: ${pass} passed, ${fail} failed, ${skipped} filtered out"
if [[ $((pass + fail)) -eq 0 ]]; then
  echo "no test matches '${FILTER}'" >&2
  exit 1
fi
[[ ${fail} -eq 0 ]]
