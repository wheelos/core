# Performance testing

Performance testing measures throughput, latency, delivery reliability, and
zero-copy behavior under controlled workloads. It does not replace correctness
tests.

## Short regression check

The pull-request performance layer contains bounded deterministic checks. It is
a regression guard, not the release performance gate.

Inside the test container:

```bash
bazel test --config=ci //tests:performance_regression --nocache_test_results
```

Success requires the test command to exit with status `0`.

## Performance baseline

The baseline script builds `benchmark_monitor` and its worker processes, runs
the repository workload matrix, and writes machine-readable and human-readable
reports.

From the repository root inside the test container:

```bash
bash scripts/release/run_performance_baseline.sh \
  --outdir artifacts/validation/performance/quick
```

The default mode is quick. For a controlled full baseline, use:

```bash
bash scripts/release/run_performance_baseline.sh \
  --outdir artifacts/validation/performance/full \
  --full
```

Do not use `--skip-large-message-comparison` when deciding whether the complete
baseline was evaluated.

The report directory contains:

| File | Contents |
| --- | --- |
| `baseline.json` | Case configuration, environment, throughput, latency, reliability, and zero-copy evidence |
| `summary.md` | Required-case summary and large-message Protobuf/POD comparison |
| `benchmark.log` | Combined benchmark output |
| `metadata.txt` | Timestamp, Git commit, Bazel version, mode, and kernel |

Add container image digest, CPU, memory, and transport settings to the run
record when those values are outside `metadata.txt`.

## Interpret the result

A complete release-facing performance report must contain the expected cases:

```python
import json

report = json.load(open("artifacts/validation/performance/full/baseline.json"))
results = report["results"]
required = [
    result for result in results
    if result.get("required_for_release", True)
]

assert required, "no required performance cases were evaluated"
assert all(result["success"] for result in required)
assert all(
    result["reliability"]["total_loss"] == 0
    for result in required
), "required performance case lost packets"
```

The script exits non-zero for failed required cases. Review `baseline.json`
anyway so that a missing case or skipped stage is not mistaken for success.

Use these measurements together:

- **Throughput:** messages/s and MiB/s for the relevant message and topology.
- **Latency:** percentiles from the JSON report; `summary.md` emphasizes p99.
- **Reliability:** `total_loss` and `loss_rate`, not throughput alone.
- **Zero-copy:** borrowed-message counts and copy counts. A zero-copy claim
  requires the expected borrowed path with copy count `0`.
- **Large messages:** SHM Protobuf and Iceoryx POD behavior at comparable
  payload sizes, subject to transport payload limits.

The suite can mark exploratory points as non-required. They describe capacity
boundaries and should not be promoted into hard release thresholds without a
separately approved baseline.

An `inter_host` case in the local benchmark uses a synthetic host address on
one machine. It does not prove cross-machine networking. Use
`scripts/testing/cross_host_rtps_check.py` for the isolated cross-container
RTPS scenario.

## Additional performance scopes

### Zero-loss capacity

The default baseline does not run the capacity search. Request it explicitly:

```bash
bash scripts/release/run_performance_baseline.sh \
  --outdir artifacts/validation/performance/capacity \
  --full \
  --run-zero-loss-capacity
```

The search writes its report below `capacity/`, including
`zero_loss_capacity.json` and `zero_loss_capacity.md`. Treat capacity as a
separate result from the fixed workload matrix.

### Record processing

Record-format comparison requires local protobuf and mixed-POD fixtures
representing the customer workload:

```bash
bash scripts/release/run_record_pod_performance_baseline.sh \
  --protobuf-record /absolute/path/to/protobuf.record \
  --mixed-record /absolute/path/to/mixed-pod.record \
  --outdir artifacts/validation/performance/record
```

The script rejects network filesystems by default because filesystem latency
would change the measurement. `--allow-network-fs` produces diagnostic data
only and must not be used to publish a storage performance result.

### Isolated cross-container RTPS

Use [`scripts/testing/cross_host_rtps_check.py`](https://github.com/wheelos/core/blob/main/scripts/testing/cross_host_rtps_check.py)
when network transport through separate containers is part of the workload.
Do not infer this result from a single-host benchmark.

## Reporting checklist

- State quick/full mode, exact command, source commit, and image digest.
- Name the message type, payload size, frequency, coverage, publishers,
  subscribers, and transport.
- Include `baseline.json`, `summary.md`, `benchmark.log`, and `metadata.txt`.
- Report throughput, latency, loss, and zero-copy evidence separately.
- Compare against a baseline from the same controlled environment, not against
  an unrelated machine or build mode.

## Source references

- [Performance baseline script](https://github.com/wheelos/core/blob/main/scripts/release/run_performance_baseline.sh)
- [Performance benchmark targets](https://github.com/wheelos/core/blob/main/tests/perf_test/BUILD)
- [Record performance baseline](https://github.com/wheelos/core/blob/main/scripts/release/run_record_pod_performance_baseline.sh)

## Next

- [Stability and memory-leak testing](stability.md)
- [Testing and validation overview](index.md)
- [Runtime tools](../guides/tools/index.md)
- [Release qualification](release-qualification.md#mandatory-release-qualification)
