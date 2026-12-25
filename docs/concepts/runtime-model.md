# Runtime model

WheelOS Core packages applications and Core tools into a relocatable runtime
directory. A process uses the runtime selected by `bin/setup.bash`; behavior
does not depend on the caller's current directory.

## Runtime, module, and product

The three terms describe different levels of assembly:

| Term | Meaning |
| --- | --- |
| Module | An application contribution: executables or component libraries plus owned configuration, DAGs, launch files, and assets. |
| Product | A complete runtime assembled from Core tools and selected modules. |
| Runtime | The resulting directory tree used by `mainboard`, `cyber_launch`, applications, and tools. |

The `//:core` product is the development runtime. It includes Core tools and
the CPU examples. `//:core_deb` is the tools-only runtime package used for
installation.

## Runtime layout

Every product uses the same layout:

```text
<runtime>/
├── bin/
│   ├── setup.bash
│   ├── mainboard
│   ├── cyber_launch
│   ├── cyber_monitor
│   ├── cyber_recorder
│   └── <module>/<executables>
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

Source builds, archives, and installations preserve this layout. Moving a
runtime therefore does not require changing its commands.

## Activating a runtime

Source `bin/setup.bash` once in every shell that runs Core commands:

```bash
source bazel-bin/core/bin/setup.bash
```

The script sets `WHEELOS_RUNTIME_ROOT`, adds runtime binaries and libraries to
the process search paths, and configures Python imports. Inside the
development container, interactive shells automatically source
`bazel-bin/core/bin/setup.bash` after the first `bazel build //:core`; explicit
source commands remain safe and are required in non-interactive shells.

## Process startup

Components do not provide a native `main()` entry point. `mainboard` reads a
DAG, loads the declared component library, and calls the component lifecycle.
`cyber_launch` starts one or more `mainboard` processes described by a launch
file.

```bash
# One DAG
mainboard -d dag/timer_component_example/timer.dag

# One or more processes
cyber_launch start launch/timer_component_example/timer.launch
```

Use `//:core` while developing and validating. Use `//:core_deb` when only
Core tools are needed on a deployment target.

## Related documentation

- [Quick start](../getting-started/quickstart.md)
- [Runtime assembly reference](../reference/runtime-composition.md)
- [Timer component example](../examples/timer-component.md)
