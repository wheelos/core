# WheelOS runtime layout

A WheelOS runtime is a relocatable application directory. Bazel build output,
an extracted archive, and an installed application share the same layout:

The `//:core` and `//examples/gpu:gpu_runtime` targets use this
layout.

```text
<runtime>/
├── bin/
│   ├── setup.bash
│   ├── mainboard
│   ├── cyber_launch
│   ├── cyber_recorder
│   ├── cyber_monitor
│   └── <module>/<application executables>
├── lib/
│   ├── lib*.so*
│   └── python/
├── conf/
├── dag/
├── launch/
└── assets/
```

The three normal user actions are:

```bash
bazel build //:core
source <runtime>/bin/setup.bash   # automatic in dev container interactive shells
cyber_launch start launch/timer_component_example/timer.launch
```

For one DAG, use:

```bash
mainboard -d dag/localization/localization.dag
```

The development container does not select a runtime automatically. Use the
same explicit setup command inside or outside the container.

## Directory contract

| Directory | Contents |
| --- | --- |
| `bin/` | Core tools and module executables under `bin/<module>/`. `setup.bash` exports the runtime environment. |
| `lib/` | Core libraries, module shared libraries, third-party libraries, and Python extensions. Component libraries live directly in `lib/`. |
| `conf/` | Cyber configuration and application configuration, optionally organized by module. |
| `dag/` | Component DAG files. |
| `launch/` | Cyber Launch XML files. |
| `assets/` | Models, maps, calibration, fixtures, and other runtime assets. |

Relative config, DAG, launch, and asset keys resolve from the runtime
directory, not the caller's working directory. For `mainboard -d`, a bare
filename is resolved under runtime `dag/`; other relative keys are resolved
under the runtime root. A leading `./` still denotes a runtime-relative key;
parent traversal is rejected. Explicit absolute config, DAG, launch, or
library paths identify external files; asset keys stay relative to `assets/`.

## Bzlmod and Bazel

Bzlmod owns Core and algorithm dependency versions. Bazel materializes every
selected module into one runtime directory. Application repositories provide
two small declarations:

```python
load("@wheelos_core//runtime:runtime.bzl", "runtime_module")

runtime_module(
    name = "localization",
    components = [":liblocalization.so"],
    confs = glob(["conf/**"]),
    dags = glob(["dag/**"]),
    launches = glob(["launch/**"]),
    assets = glob(["assets/**"]),
)
```

```python
load("@wheelos_core//runtime:runtime.bzl", "runtime_product")
load("@wheelos_core//runtime:runtime.bzl", "runtime_archive")
load("@rules_pkg//pkg:tar.bzl", "pkg_tar")

runtime_product(
    name = "robot",
    modules = [
        "@localization//:localization",
        "@perception//:perception",
    ],
)

runtime_archive(
    name = "robot_archive",
    runtime = ":robot",
)

pkg_tar(
    name = "robot_tar",
    deps = [":robot_archive"],
    extension = "tar.gz",
)
```

`runtime_module` declares module-owned inputs. `runtime_product` assembles Core
tools, Python bindings, selected modules, and a standard runtime directory.
No module or runtime rule starts a process. Downstream repos that declare
`bazel_dep(name = "wheelos_core", ..., repo_name = "core")` load the same
rules via `@core//runtime:runtime.bzl`.

`confs`, `dags`, `launches`, and `assets` preserve the path below the
first matching `conf`, `dag`, `launch`, or `assets` source directory under
the corresponding `<category>/<module>/` destination. This also applies to
external repository inputs. If no matching directory exists, the basename is
used. Contributions to the same destination must have identical contents.
Use `files` for explicit module-owned destinations, such as
`{"models/model.bin": "assets/models/localization/model.bin"}`.

`runtime_archive` preserves executable permissions and interpreter symlinks
when packaging the Bazel directory artifact. Source builds, archives, and
installations use the same filesystem layout. When runfiles reference the same
declared shared library or Python extension, they use relative links to the
product's copy, so relocation does not require duplicate binaries.

## Environment

`bin/setup.bash` is the only shell environment entry point. It:

- discovers the runtime root from its own location,
- exports `WHEELOS_RUNTIME_ROOT`,
- prepends `bin/` to `PATH`,
- prepends `lib/` to `LD_LIBRARY_PATH`,
- prepends `lib/python/` to `PYTHONPATH`,
- replaces environment entries from a previously sourced runtime without
  retaining Bazel cache paths.

Native C++ commands in `bin/` or `bin/<module>/` can derive the runtime root
from `/proc/self/exe`. Source
the setup before running tools: Python commands and shared-library lookup use
the environment it configures. Container-specific libraries, such as TensorRT
and CUDA, are supplied by the host/container environment.

The supported process environment variables are:

- `WHEELOS_RUNTIME_ROOT`: runtime root, derived by setup.

Legacy `CYBER_PATH` and `APOLLO_ROOT_DIR` variables are not part of the
runtime contract. Existing Cyber environment variables such as domain ID,
network IP, and glog settings remain explicit process settings.

## Native lookup

Cyber resolves relative config keys under the selected runtime root and asset
keys under its `assets/` directory. Config keys must be safe relative paths.
Parent traversal, broken symlinks, and symlinks escaping the relevant root are
rejected. Explicit absolute paths can be used for external files.

The default component library lookup is:

```text
<runtime>/lib/<module_library filename>
```

Bare library filenames resolve under `lib/`; relative paths with directory
prefixes resolve under the runtime root.

## Packaging

```bash
bazel build //:core
bazel build --config=release //:core_deb
```

Archive and package targets contain the runtime tree. They do not copy the
source checkout or inject a build sandbox path into executable resources.
Packaging tools may choose a different installed prefix, but must preserve
the runtime directory layout and setup script behavior.
