# Runtime modules and applications

WheelOS builds application runtimes with two Bazel declarations:

- `runtime_module` describes one algorithm or application module.
- `runtime_product` assembles Core plus selected modules into one runtime directory.

Neither declaration starts a process.

The `//:core` target uses these declarations (combining Core tools and CPU
examples for development; `//:core_deb` packages a private tools-only runtime
without examples). Module
repositories contribute their own files; product repositories choose modules,
configuration, and versions. Neither declaration is a command users run.

## Runtime principles

- Source builds, archives, and installed products use the same layout: source
  `bin/setup.bash`, then run `mainboard`, `cyber_launch`, and `cyber_*` tools.
- Modules own their components, DAGs, Launch files, configuration, flags, and
  assets; Core provides the runtime, shared tools, and resource-loading APIs.
  A product selects modules and collects their shared dependencies once.
- A shared Cyber runtime does not require one monolithic `.so`. The product
  contains one selected shared Core library; each process has its own mapping.
  Same-process components must share it rather than statically embedding Core.

## `runtime_module`

Load `runtime_module` from `@wheelos_core//runtime:runtime.bzl`.

```python
load("@wheelos_core//runtime:runtime.bzl", "runtime_module")

runtime_module(
    name = "localization",
    components = [":liblocalization.so"],
    executables = [":localization_tool"],
    confs = glob(["conf/**"]),
    dags = glob(["dag/**"]),
    launches = glob(["launch/**"]),
    assets = glob(["assets/**"]),
)
```

| Field | Meaning |
| --- | --- |
| `name` | Module name used for documentation and module namespace. |
| `components` | Shared-library targets. Libraries are collected into runtime `lib/`. |
| `executables` | Native or Python executables collected under `bin/<module>/`. |
| `confs` | Configuration files collected under runtime `conf/`. |
| `dags` | DAG files collected under runtime `dag/`. |
| `launches` | Launch files collected under runtime `launch/`. |
| `assets` | Models, maps, fixtures, and other resources collected under runtime `assets/`. |

These lists preserve paths below the first matching category directory under
the module name, including for external labels; when no matching directory is
present they use the basename. Use `files` for explicit runtime-relative
destinations. Generated runtime paths must remain safe, relative, and unique.

## `runtime_product`

Load `runtime_product` from `@wheelos_core//runtime:runtime.bzl`.

```python
load("@wheelos_core//runtime:runtime.bzl", "runtime_product")

runtime_product(
    name = "robot",
    modules = [
        "@localization//:localization",
        "@perception//:perception",
        "@control//:control",
    ],
)
```

| Field | Meaning |
| --- | --- |
| `name` | Runtime Bazel target and output directory name. |
| `modules` | Module contributions to assemble. |
| `files` | Optional product-owned label-to-destination mappings. |

`files` replaces individual module files at exactly matching `conf/`, `dag/`,
or `launch/` destinations. It does not merge configuration fields or override
files inside directory inputs. Set `cyber_conf` to select Core's configuration.
Core supplies the shared tools; modules do not package a separate Core runtime.

Run a module executable as `"$WHEELOS_RUNTIME_ROOT/bin/localization/localization_tool"`.
In a binary Launch module, set `<executable>bin/localization/localization_tool</executable>`;
Cyber Launch resolves that path against the selected runtime, independently of
the process working directory.

The target produces a directory containing:

```text
bazel-bin/core/
├── bin/
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

For a product in this checkout, build and run it with:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
cyber_launch start launch/timer_component_example/timer.launch
```

For one DAG:

```bash
mainboard -d dag/localization/localization.dag
```

## Bzlmod version ownership

Bzlmod is the dependency authority for Core and algorithms:

- application and algorithm repositories declare Core and shared library
  dependencies through `MODULE.bazel`,
- the top-level application selects module versions and owns its lockfile,
- Bazel builds one dependency graph for the runtime,
- packaging does not download undeclared models or dependencies.

Version selection alone does not establish ABI compatibility or eliminate
statically embedded copies. Product integration must validate native library
loading, including dynamically loaded plugins, in the target environment.

Container-specific system libraries, such as TensorRT and CUDA, come from the
development or release container. Repositories must not add ad hoc host package
installs to make a runtime work.

## Relocation

The runtime directory may be moved without changing DAG or Launch files.
Source its setup after moving it to select its libraries and Python imports.
Native C++ tools can also discover the runtime root from their executable
location, but runtime libraries currently require the sourced environment.

Source a runtime setup to configure shell `PATH`, Python imports, and optional
library search paths:

```bash
source /path/to/runtime/bin/setup.bash
```

`WHEELOS_RUNTIME_ROOT` selects the complete runtime, including configuration
and assets. Launch processes use that same root.

For detailed layout and lookup rules, see
[WheelOS runtime layout](https://github.com/wheelos/core/blob/main/runtime/README.md).

## How runtime resources are loaded

The following paths are runtime-relative, not relative to the shell's working
directory or to the file containing the reference:

1. `bin/setup.bash` selects the runtime by setting `WHEELOS_RUNTIME_ROOT`,
   `PATH`, `LD_LIBRARY_PATH`, and `PYTHONPATH`. A native executable can infer
   the root from `/proc/self/exe` when it lives in `bin/` or `bin/<module>/` and the root has
   `conf/cyber.pb.conf`; `cyber_launch` requires the environment to be sourced.
2. `cyber_launch start launch/timer_component_example/timer.launch` resolves and parses the
   Launch XML, groups library modules by process, and starts `mainboard` with
   their `dag_conf` entries. A bare Launch filename is looked up under
   `launch/`.
3. `mainboard` resolves each DAG, parses its protobuf text, loads the
   `module_library` shared library and instantiates its registered component
   classes. A bare DAG filename is looked up under `dag/`; a bare library
   filename is looked up under `lib/`. A relative library path containing
   directories is relative to the runtime root.
4. Component initialization resolves `config_file_path` and
   `flag_file_path` from the DAG. The flag file is passed to gflags; the
   component reads its configuration explicitly, for example by calling
   `GetProtoConfig(&config)` in `Init()`. Cyber's own default configuration
   is `conf/cyber.pb.conf`. gflags values are process-global, so components
   sharing a process must not assume their flag settings are isolated.
5. Application code resolves model, map or other asset keys through
   `apollo::cyber::common::ResourceManager::ResolveAssetPath`. The key is
   relative to `assets/`; the API returns a path, and the application or its
   library still performs the actual model or data load. Use
   `ResolveConfigPath` for a configuration file and `ResolveConfigDirectory`
   for a configuration directory. Relative configuration paths are resolved
   within the runtime root; explicit absolute paths are also supported.

For example, a module named `localization` contributing
`conf/localization.pb.txt`, `conf/localization.flags`, `dag/localization.dag`, and
`assets/models/model.bin` produces:

```text
conf/localization/localization.pb.txt
conf/localization/localization.flags
dag/localization/localization.dag
assets/localization/models/model.bin
```

A Launch file can select the DAG:

```xml
<cyber>
  <module>
    <name>localization</name>
    <dag_conf>dag/localization/localization.dag</dag_conf>
    <process_name>localization</process_name>
  </module>
</cyber>
```

For an illustrative registered `LocalizationComponent`, the DAG can declare:

```protobuf
module_config {
  module_library: "liblocalization.so"
  components {
    class_name: "LocalizationComponent"
    config {
      name: "localization"
      config_file_path: "conf/localization/localization.pb.txt"
      flag_file_path: "conf/localization/localization.flags"
    }
  }
}
```

Supply reader entries matching the component's message inputs, if any. In
`Init()`, the component can parse the declared protobuf configuration with
`GetProtoConfig(&config)`. To find the model in component code:

```cpp
#include <string>

#include "cyber/common/resource_manager.h"

std::string model_path;
if (!apollo::cyber::common::ResourceManager::ResolveAssetPath(
        "localization/models/model.bin", &model_path)) {
  return false;
}
// Pass model_path to the model loader.
```

The target using this header depends on
`@wheelos_core//cyber/common:resource_manager`. For protobuf config and asset
files, `ResourceManager` also provides `LoadConfigProto` and `LoadAssetProto`.
Component config and flag paths starting with `assets/` use the asset resolver.

Relative config and asset lookup rejects parent traversal and symlinks that
escape the relevant root; missing or unreadable resources fail explicitly.
Config, DAG, Launch and library paths may also be explicit absolute paths;
`ResolveAssetPath` accepts only safe keys relative to `assets/`.

The C++ root and resource APIs are implemented in Core's
`cyber/common/environment.h` and `cyber/common/resource_manager.*`, not
delegated to a separate `pkgs/common` package. Launch resolution is implemented
in `cyber/tools/cyber_launch/cyber_launch.py`, and DAG/library loading in
`cyber/mainboard/module_controller.cc`. Applications can call the Core
resource API directly; unrelated helpers in other repositories are not part
of this contract. The Python Launch resolver implements the same root-relative
contract separately; it does not call the C++ resource manager.
