# Runtime layout

A WheelOS runtime is a relocatable directory. A Bazel build output, extracted
archive, and installed application use the same layout and activation
interface.

```text
<runtime>/
├── bin/
│   ├── setup.bash
│   ├── mainboard
│   ├── cyber_launch
│   ├── cyber_monitor
│   ├── cyber_recorder
│   └── <module>/<application executables>
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

## Directory contract

| Directory | Contents |
| --- | --- |
| `bin/` | Core tools, `setup.bash`, and module executables under `bin/<module>/` |
| `lib/` | Runtime libraries, component libraries, and Python extensions |
| `conf/` | Cyber and application configuration |
| `dag/` | Component DAG declarations |
| `launch/` | Process orchestration files |
| `assets/` | Models, maps, calibration, fixtures, and other runtime data |

`runtime_module` contributes module-owned files and `runtime_product` assembles
Core tools and selected modules. Neither rule starts a process.

## Environment

Source the runtime entry point before running tools:

```bash
source /path/to/runtime/bin/setup.bash
```

`bin/setup.bash` derives the runtime root from its own location and exports
`WHEELOS_RUNTIME_ROOT`, `PATH`, `LD_LIBRARY_PATH`, and `PYTHONPATH`. It
replaces entries from a previously sourced runtime instead of retaining a
mixture of runtimes.

Native executables under `bin/` and `bin/<module>/` can derive the runtime
root from their executable location. Python programs and dynamic library
lookup still require the environment configured by `setup.bash`.

## Resource lookup

- Relative configuration, DAG, Launch, and asset keys resolve from the
  runtime root.
- `mainboard -d` accepts a bare DAG filename under `dag/`.
- A leading `./` still means a runtime-relative key; parent traversal is
  rejected.
- Absolute configuration, DAG, Launch, and library paths identify external
  files.
- Asset keys remain relative to `assets/`.
- Symlinks escaping the relevant runtime root are rejected.

## Packaging

`runtime_archive` preserves executable permissions and interpreter links.
Archive and Debian packaging steps preserve the layout, so a moved or installed
product continues to use the same `bin/setup.bash` activation command.

The complete source contract and Bazel examples are in
[`runtime/README.md`](https://github.com/wheelos/core/blob/main/runtime/README.md). Module and product fields are
defined in the
[runtime composition reference](runtime-composition.md).
