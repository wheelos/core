# Diagnose the runtime

Use `cyber_diag` for a quick, repeatable check of the host and runtime
prerequisites before investigating application logic.

## Run the default checks

With the runtime active, run:

```bash
cyber_diag
```

The default checks cover environment, IPC, network, and disk configuration.
The command prints one line per check and a final pass, warning, and failure
summary. A warning reports a condition that may prevent some workloads; a
failure requires action.

## Add live topology checks

Inspect the discovery path as well:

```bash
cyber_diag --topology
```

This starts a temporary Cyber RT node and performs a live discovery check. It
is intentionally opt-in so the basic command remains fast and does not require
a complete application stack.

## Save machine-readable results

Use JSON for support bundles and CI logs:

```bash
cyber_diag --json
```

Use strict mode in validation scripts when warnings should fail automation:

```bash
cyber_diag --json --strict
```

## Check a specific recording directory

When a recorder will write to a mounted volume, check free space on that target:

```bash
cyber_diag --record-dir /var/lib/wheelos/records
```

Run only selected checks when isolating one subsystem:

```bash
cyber_diag --check env,ipc,net,disk
```

Valid check names are `env`, `ipc`, `net`, and `disk`.

## Suggested diagnostic sequence

Use this sequence before collecting a support report:

1. Run `cyber_diag --topology`.
2. Start the smallest affected process with the same runtime.
3. Check discovery with `cyber_node list`, `cyber_channel list`, and
   `cyber_service list`.
4. Confirm message flow with `cyber_channel hz` or `cyber_channel echo`.
5. Record a short interval with `cyber_recorder`.

This sequence separates host prerequisites, initialization, discovery,
transport, and message handling without changing application code.
