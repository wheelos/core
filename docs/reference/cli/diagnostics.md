# Runtime diagnostics command

`cyber_diag` runs bounded host and runtime checks and returns a stable summary
for interactive use or automation.

## Synopsis

```text
cyber_diag [--check env,ipc,net,disk]
           [--record-dir DIRECTORY]
           [--topology] [--json] [--strict]
```

| Option | Meaning |
| --- | --- |
| `--check LIST` | Comma-separated checks from `env`, `ipc`, `net`, and `disk`; default runs all four |
| `--record-dir DIR` | Directory whose free space is checked for recording; default is the current directory |
| `--topology` | Opt in to a live discovery check using a temporary Cyber node |
| `--json` | Emit machine-readable JSON |
| `--strict` | Return non-zero for warnings as well as failures |
| `-h`, `--help` | Print usage |

The process returns a non-zero status when selected checks fail, JSON output
cannot be produced, or strict mode is active and warnings occur.

## Examples

Run the default checks:

```bash
cyber_diag
```

Run environment, IPC, and disk checks against a recording volume:

```bash
cyber_diag --check env,ipc,disk --record-dir /var/lib/wheelos/records --strict
```

Run a live discovery check and save JSON:

```bash
cyber_diag --topology --json > /tmp/cyber-diag.json
```

## Related pages

- [Diagnose the runtime](../../guides/tools/diagnosis.md)
- [Runtime tools](../../guides/tools/index.md)
