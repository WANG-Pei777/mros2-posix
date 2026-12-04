# Selectable QoS on mros2-posix

This branch carries the QoS work of
[WANG-Pei777/mros2-esp32](https://github.com/WANG-Pei777/mros2-esp32/tree/qos)
over to mros2-posix, so the same RTPS stack, apps and host tests run on a
Linux machine (for example a Raspberry Pi) instead of an ESP32-S3.

```text
Linux host (mros2-posix + embeddedRTPS + QoSProfile)  <-- Ethernet / UDP / RTPS -->  ROS 2 host (Fast DDS)
```

The QoS policies, their checks and the RTPS behaviour are those of the
mros2 and embeddedRTPS forks on their `qos` branches; see the mros2-esp32
README for the policy table. Nothing in the protocol code is specific to
this port.

## What is here

| path | contents |
|---|---|
| `mros2` (submodule) | WANG-Pei777/mros2 `qos`, which pins WANG-Pei777/embeddedRTPS `qos` |
| `include/rtps/config.h` | RTPS build parameters, same as mros2-esp32 `platform/rtps/config.h` |
| `include/mros2-platform.h` | `mros2_platform_network_connect()`: brings up lwIP and sets the RTPS IP from `NETIF_IPADDR` |
| `cmake/mros2_params.cmake` | build parameters with the mros2-esp32 names and ranges |
| `platform/esp_compat/` | the ESP-IDF calls the apps use, on POSIX (see below) |
| `platform/benchmark_telemetry/` | POSIX version of the board telemetry component |
| `workspace/qos_eval`, `workspace/seven_qos_*`, `workspace/step*` | the mros2-esp32 apps, source unchanged except where noted |
| `tests/`, `scripts/test/run_host_tests.sh` | the mros2-esp32 C++ host tests, plus a test for `esp_compat` |
| `tools/echo_cpp/` | ROS 2 host nodes: echo responder, RTT probe, QoS compatibility probe |
| `upstream_bench/` | notes and echo node for the upstream comparison arm |

## Building

```bash
git clone --recursive -b qos https://github.com/WANG-Pei777/mros2-posix.git
cd mros2-posix
```

Set the interface address in `include/netif.h` (`NETIF_IPADDR`,
`NETIF_NETMASK`, `NETIF_GW`) and the ROS 2 host in an untracked
`include/rtps/config_local.h`:

```cpp
// included inside namespace rtps::Config by include/rtps/config.h
const std::array<uint8_t, 4> REMOTE_PARTICIPANT_IP{192, 168, 11, 2};
```

Then build an app, with build parameters after the app name:

```bash
bash build.bash all qos_eval
bash build.bash all qos_eval -DMROS2_RTPS_HEARTBEAT_PERIOD_MS=100 -DMROS2_QOS_HISTORY_DEPTH=10
bash build.bash all qos_eval -DMROS2_QOS_EVAL_LOSSY=ON
./cmake_build/mros2-posix
```

The executable is always `cmake_build/mros2-posix`. Use `build.bash all`
(not `up`) when changing app or parameters, since CMake keeps cached values.
The parameters each app accepts, with their defaults and checks, are at the
top of its `Filelists.cmake`; they are the same as in the ESP-IDF project.
`MROS2_QOS_FULL_RELIABLE_REPLY=1` and `MROS2_QOS_MODE=best_effort` are read
from the environment at configure time, as on ESP32.

The build uses C++20, like ESP-IDF 5.1 (embeddedRTPS relies on the
defaulted `operator!=` of `GuidPrefix_t`).

## ESP-IDF calls on POSIX

`platform/esp_compat/include` has headers with the ESP-IDF names, so the
apps compile without changes. `esp_compat.cpp` also provides `main()`, which
calls the app's `app_main()`.

| ESP-IDF | here |
|---|---|
| `esp_timer_get_time` | `CLOCK_MONOTONIC` in microseconds |
| `esp_get_free_heap_size`, `esp_get_minimum_free_heap_size` | a notional budget (`MROS2_POSIX_HEAP_BUDGET_BYTES`, default 8 MiB) minus the bytes malloc reports in use; only differences are meaningful |
| `esp_crc32_le` | same CRC-32 as ESP-IDF |
| `nvs_*` (u32 only) | one file per key under `$MROS2_POSIX_NVS_DIR` (default `./nvs`) |
| FreeRTOS semaphores, `vTaskSuspend`, `uxTaskGetStackHighWaterMark` | pthread mutexes; suspend blocks the thread; high-water mark 0 |
| `gpio_*`, `rmt_*` (status LED) | no-ops / `ESP_ERR_NOT_SUPPORTED` |
| `esp_log_*` | printf with the ESP log level filter |

## Telemetry

`platform/benchmark_telemetry` keeps the API, the 100 ms sampling schedule
and the `BENCH_*` records of the ESP32 component, so the same parsers read
both. The values come from the host:

- `idle0_us`, `idle1_us`: kernel idle time of CPU 0 and 1 (`/proc/stat`;
  `host_processor_info` on macOS). The resolution is one kernel tick, usually
  10 ms, so a single 100 ms sample is coarse; compare over the whole window.
- `free_*`, `min_*`: the `esp_compat` heap figure above.
- `BENCH_TASK`: the threads of the process from `/proc/self/task` (Linux);
  `runtime_us` is user + system time, `stack_hwm_bytes` is 0,
  `core_affinity` is the CPU the thread last ran on, `state` the `/proc`
  state letter.
- No allocation-failure hook and no GPIO marker; those fields stay 0.

CPU and memory figures from a Linux host are not comparable with the
ESP32 numbers; use them to compare builds on the same machine.

## Tests

```bash
bash build.bash all echoback_string       # once: installs the cmsis-posix headers
./scripts/test/run_host_tests.sh          # CXX=clang++ on macOS
```

CI (`.github/workflows/ci.yml`) runs the host tests and builds every app
on Ubuntu.

## Changes to the ported apps

- `step9b_keep_all_bidirectional`: called `mros2::spin_once()`, which mros2
  does not have (the ESP32 project never compiled this file). The call is
  removed; subscriber callbacks run on the RTPS thread.
- `qos_eval/app_lossy.cpp`: used the removed `mros2::QOS_DEFAULT`; now a
  default `QoSProfile` (Reliable, Volatile, Keep Last(10)).

## Not ported

- Wi-Fi bring-up and reconnect (`platform/wifi`): the host network is used.
- ESP32 serial, flashing and campaign scripts (`scripts/experiment`,
  `scripts/validation`) and their Python tests: they drive a board over a
  serial port. Run the apps directly and collect stdout instead.
- Measurement data and protocols of the ESP32 campaigns
  (`data/`, `docs/benchmark`); they describe the ESP32 runs.
- micro-ROS comparison (`microros_bench`): micro-ROS needs an MCU transport.
