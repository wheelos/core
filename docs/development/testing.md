# Testing and debugging Core

Use the narrowest test layer that exercises the changed contract, then run the
relevant container stage before requesting review. Passing unit tests does
not replace integration, installed-package, performance, or hardware
evidence.

## Test layers

| Layer | Bazel suite | Use it for |
| --- | --- | --- |
| Unit | `//tests:unit` | Module logic, bounds, error handling, and ownership |
| Integration | `//tests:integration` | Discovery, transport, scheduling, tools, components, and process lifecycle |
| Performance regression | `//tests:performance_regression` | Bounded deterministic checks for metrics overhead, scheduler jitter, and zero-copy behavior |
| Installed-package E2E | `scripts/testing/container_test.py package` then `e2e` | Exact candidate `.deb`, wheel, and sdist behavior without checkout or Bazel outputs |
| Hardware | `//tests:hardware` | CUDA/NvSci contracts on an explicitly qualified runner |

The canonical release gates and owners are defined in
[Release qualification](../validation/release-qualification.md). Performance,
two-hour stability, and leak procedures are in
[Testing and validation](../validation/index.md).

## Fast developer checks

Inside the Ubuntu development container, build the runtime once:

```bash
bazel build //:core
```

Run a focused target while developing:

```bash
bazel test --config=ci //cyber/node:writer_test --test_output=errors
```

Run the standard CPU suites:

```bash
bazel test --config=ci //tests:unit --test_output=errors
bazel test --config=ci //tests:integration --test_output=errors
bazel test --config=ci //tests:performance_regression \
  --nocache_test_results --test_output=errors
```

Integration and performance tests use process discovery, shared memory, and
timing. Do not treat a cached result from different IPC or container
conditions as a new verification.

## Isolated container checks

Use the host-side container runner when the result should be reproducible and
independent of the caller's shell:

```bash
python3 scripts/testing/container_test.py unit
python3 scripts/testing/container_test.py integration
python3 scripts/testing/container_test.py package
python3 scripts/testing/container_test.py e2e
```

Each stage stores its log, image identity, exit status, and Bazel reports under
`artifacts/testing/<stage>`. The package stage creates the candidate consumed
by E2E; do not substitute `bazel-bin` outputs for an installed candidate.

Run a focused diagnostic without promoting it to release evidence:

```bash
python3 scripts/testing/container_test.py diagnostic \
  --target //tests/integration_test:cross_process_churn_test \
  --outdir artifacts/testing/retry
```

Diagnostic output is preserved for investigation. It cannot satisfy a missing
qualification gate.

## Installed-artifact E2E

The E2E cases require only the installed artifacts, release fixtures, and a
runtime-only container. They run independent processes against the packaged
runtime and exact Python distribution bytes.

See the source procedure in
[`tests/e2e/README.md`](https://github.com/wheelos/core/blob/main/tests/e2e/README.md)
for:

- candidate layout and checksum verification;
- full native and `--wheel-only` scopes;
- fixtures and private result directories;
- the exact scenarios covered by `report.json`.

`--wheel-only` qualifies Python packaging and process behavior only. It does
not qualify the Debian runtime, native recorder, or `mainboard`.

## Manual and hardware tests

Tests tagged `manual` are intentionally excluded from ordinary CPU suites.
Run them only on the required hardware and with the appropriate configuration.
Examples include:

- `//tests:hardware`: CUDA, CUDA IPC, NvSci, and GPU zero-copy
- `//cyber/record:record_file_integration_test`: exclusive record-file test

The hardware suite requires a compatible driver and native GPU environment.
A CPU result does not imply a GPU pass.

## Test placement

Keep a test in the Bazel package that owns the implementation. Every explicit
test must be assigned to a layer in `tests/BUILD`; the classification check
rejects missing or stale ownership:

```bash
python3 scripts/testing/check_test_layers.py
```

Do not add a process, IPC, or performance problem to the unit layer merely to
make discovery easy. Likewise, do not turn timing-sensitive performance
regressions into brittle absolute thresholds.

## Debugging failures

1. Reproduce with a fresh test-results cache.
2. Preserve the failing log, test XML, JSON report, and build-event file.
3. Check the active runtime, IPC, shared-memory limit, and transport.
4. Reduce to the owning layer before changing another module.
5. For flaky timing behavior, rerun once as `diagnostic`; preserve both
   results and do not overwrite the initial failure.

Use [Runtime tools](../guides/tools/index.md) for topology and channel checks,
and [Troubleshooting](../guides/operations/troubleshooting.md) for environment
failures.

## Before submitting

- Add or update the adjacent unit/integration test.
- Run the owning layer and any impacted container stage.
- Run relevant lint checks in the test container.
- Record commands and results in the pull request.
- State any skipped hardware, performance, stability, or leak gate explicitly.
