# Upstream mros2-posix baseline

The comparison arm for this fork is upstream mros2-posix:

```text
https://github.com/mROS-base/mros2-posix
```

Build it in a separate clone and record its commit hash in every run
manifest instead of committing a second copy of the upstream tree. Use the
same host, network, payload, publish rate, warm-up, measurement window and
impairment schedule as the QoS build.

`echo_best_effort.py` is the ROS 2 echo node for the best-effort arm
(`ros2 run`-free: `python3 echo_best_effort.py`).
