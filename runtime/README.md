# Unified source runtime

`runtime.bzl` assembles a single module or any explicit module list with the
same development, installation and archive layout. Bzlmod resolves source
dependencies in the final product; assembly never starts devices or downloads
models.

For a beginner walkthrough and a field-by-field reference, see
[component development](../docs/guides/component-development.md) and
[runtime modules and products](../docs/reference/runtime-composition.md).

For peer product roots, prefer the complete Core-owned macro:

```starlark
load("@core//runtime:product.bzl", "runtime_product")

runtime_product(
    name = "example",
    modules = [":example_module"],
    default_dag = "dag/example_module/example.dag",
)
```

This declares `:example` (runtime tree), `:example_run`, `:example_files`,
`:example_package` (tar.gz), and `:example_install` (`pkg_install`). Single
modules and arbitrary compositions use this same interface without depending
on Apollo-Lite. Product configuration includes `files`, optional `cyber_conf`,
mutually exclusive `default_dag`/`default_launch`, and the reviewed deployment
`required_assets`/`required_configs` described below.

Core also provides `//:core`, a tools-only product with no business modules.
Use `//:core_package`, `//:core_install`, or `//:core_deb` for delivery.
The latter installs package `wheelos-core` under `/opt/wheelos/core` and
exposes command wrappers on `PATH` via `/etc/profile.d/wheelos-core.sh`.
`//:core_run` requires an explicit `--dag` or `--launch` because it has no
default entrypoint.

For lower-level assembly or custom archive formats:

```starlark
load("@core//runtime:runtime.bzl", "runtime_layout", "runtime_module", "runtime_package_files", "runtime_run")

runtime_module(
    name = "example",
    components = [":libexample.so"],
    confs = [":example.pb.txt"],
    dags = [":example.dag"],
)
runtime_layout(
    name = "runtime",
    modules = [":example"],
    default_dag = "dag/example/example.dag",
)
runtime_run(name = "run", runtime = ":runtime")
runtime_package_files(name = "package_files", runtime = ":runtime")
```

Pass `package_files` to `@rules_pkg//pkg:tar.bzl`'s `pkg_tar` or
`@rules_pkg//pkg:install.bzl`'s `pkg_install`. Both consume the same materialized
tree, preserving executable permissions. `runtime_run` accepts `--dag KEY` or
`--launch KEY`; `default_dag` and `default_launch` are mutually exclusive.
Arguments following `--` are passed literally to mainboard.

## Contributions

`RuntimeModuleInfo` exports `name`, `(File, destination)` `entries`, and declared
transitive `libraries`. `runtime_module` uses its target `name` directly as the
module namespace and accepts `components`, `executables`, `confs`, `dags`,
`launches`, `files`, and `resources`. `confs`, `dags`, and `launches` place
files under `conf/<name>/`, `dag/<name>/`, and `launch/<name>/` by basename.
A `files` value is either one exact destination (requiring one file) or a
directory ending in `/` (file basenames are appended). Directory artifacts
preserve their subtrees.

Module-owned paths are `conf/<module>/`, `dag/<module>/`, `launch/<module>/`,
`share/<module>/`, `lib/components/<module>/`, `bin/modules/<module>/` and
`assets/<module>/` or `assets/models/<module>/`. Module names must be unique.
The layout owns the common Cyber config and its single tool set. Product-owned
`files` in `runtime_product`/`runtime_layout` may explicitly override a module's
default `conf/<module>/...`, `dag/<module>/...`, or `launch/<module>/...` file.
Other conflicting contents, file/directory conflicts, missing inputs, and unsafe
paths fail. Identical files shared by declared dependencies are deduplicated.

`runtime_resources(files = [...], module_name = "...", namespace = "...")`
classifies source paths containing `conf`, `dag`, `launch`, `models`, `assets`,
`tools`, or `share`; paths after that directory are retained below the module
namespace. Models use `assets/models/<namespace>/`; `legacy_models = True`
(default) also installs explicit `models/<namespace>/` compatibility copies.
Set it false for new modules. Unclassified files are assets. `namespace` must
be the module name or begin with `<module>/`.

The layout installs declared default runfiles and `CcInfo` shared libraries,
including the core Python bindings and protobuf Python runfiles. `PyInfo.imports`
exposes `pycyber` directly alongside `cyber.python.cyber_py3` without
duplicating native extensions.
Declared `PyInfo.imports` are retained in `share/core/python_imports`; both
setup and wrappers resolve them relative to the relocated `python/` tree.
External runfiles keys are rooted under their canonical repository directory.
Repository-mapping manifests from components sharing one runtime are merged;
ambiguous mappings fail materialization.
Rules_python venv interpreter links resolve only through declared runfiles;
module wrappers use that bundled interpreter and its relocated Python home.
No host-library scanning or separate binary ABI framework is involved.
Products still declare their operating-system dependencies in packaging:
glibc, libstdc++, libatomic, Python and tool dependencies are not replaced by
the runtime tree. Algorithm products using OpenMP also require libgomp.
Installing a standalone module product does not require installing another
Core product: each product already contains its selected Core runtime.
The current Ubuntu 22.04 products select Python 3.10 in the **root**
`MODULE.bazel`, matching the system interpreter used by the command wrappers.
Core's dependency-level default does not select the consumer's default Python.
New product roots must make the same declaration (see the
[integration MODULE](../tests/e2e/MODULE.runtime-products)) or select
and qualify a different matching build/deployment Python ABI. Copying bindings
built against a newer Python into a Python 3.10 installation is unsupported.
`tools` and `python_runtime` may be replaced for hermetic assembly tests.
`required_runtime_input(message = "...")` is an analysis-failing placeholder
for configuration label flags that must be supplied.

## Relocation and deployment inputs

Source `bin/setup.bash` or invoke `bin/commands/{mainboard,cyber_launch,
cyber_recorder,cyber_monitor}`. Wrappers derive their installation root at each
invocation. `APOLLO_ROOT_DIR` and `CYBER_PATH` are that same root.
`LD_LIBRARY_PATH` contains only `<root>/lib` plus the explicit optional
`WHEELOS_RUNTIME_LIBRARY_PATH`, never the caller's Bazel cache. The default
asset root is `<root>/assets`; an explicit `WHEELOS_ASSET_ROOT` is preserved.
`WHEELOS_CONFIG_ROOT` is an ordered colon-separated list of explicit
configuration overlays, followed by the runtime root. Absolute and `./` or
`../` paths select a file directly. All commands retain the caller's working
directory; logging defaults to stderr unless configured.
Core initialization uses the same overlay resolution for `conf/cyber.pb.conf`.
Cyber requires `WHEELOS_RUNTIME_ROOT`; setup and command wrappers derive it
from their runtime. Direct binaries must set it explicitly.
Mixed processes must explicitly agree on their cross-process transport and
SHM notifier, not only their domain and message schemas; pass a common Cyber
configuration root to each participating process when product defaults differ.
Library-load failures reject mainboard startup even for a load-only DAG.

## Runtime environment settings

Every runtime includes `conf/core/runtime.env`, a commented, case-sensitive
INI file of common environment settings. Its defaults select Cyber domain 80,
disable `sysmo_start`, and set `TERM=xterm-256color` only when `TERM` is unset
or empty so interactive tools such as `cyber_monitor` have a terminal type.
Existing nonempty `TERM` values are preserved. If `TERMINFO` is unset, setup and
wrappers look for that terminal entry in `/etc/terminfo`, `/lib/terminfo`, and
`/usr/share/terminfo` and select the first matching directory. An explicitly
set `TERMINFO` wins. The terminal entry must be installed on the host. Optional
IP, logging, terminfo override and Bash completion settings are shown in the
file.

To keep changes outside the runtime installation or package upgrades, create an
external INI file with a `[defaults]` section and set its path before sourcing
setup or invoking a wrapper:

```ini
[defaults]
CYBER_DOMAIN_ID = 91
GLOG_log_dir = /var/log/wheelos
```

```bash
export WHEELOS_RUNTIME_ENV_FILE=/etc/wheelos/runtime.env
source /path/to/runtime/bin/setup.bash
```

An inherited environment variable wins over the external file, which wins over
the shipped defaults. The parser accepts only the settings listed in the
shipped file, rejects empty values and malformed files, and never executes
shell syntax. An explicitly specified missing file is an error. Re-source setup
after changing the file. `WHEELOS_CONFIG_ROOT` remains a separate overlay for
Cyber and module configuration, not an environment file selector.

When `GLOG_log_dir` is unset, wrappers and setup default `GLOG_logtostderr` to
`1`; a configured log directory must already exist and be writable. An
explicitly inherited `GLOG_logtostderr` still takes precedence, so set it to `0`
if file logging is desired and the caller previously selected stderr logging.
No log directory is created automatically. `CYBER_IP` is unset by default:
setting it changes discovery/network behavior and must match the deployment.
Set `WHEELOS_CYBER_COMPLETION = 1` to load Bash completion in interactive
shells that source setup; it does not affect command wrappers.

Setup tracks the defaults it exported so re-sourcing or switching runtimes
replaces unchanged defaults but preserves values explicitly changed by the
caller. Switching directly to another runtime's wrapper also replaces managed
runtime-specific defaults; domain and IP remain inherited across processes to
preserve the existing network contract. Launch `<environment>` values are
explicit overrides. An explicit assignment equal to an already-exported
default cannot be distinguished from an unchanged default in a shell; set it
before the first setup if it must remain an override across runtime switches.
The `WHEELOS_RUNTIME_ENV_DEFAULTS` variable is internal bookkeeping, not a
user configuration interface.

This configuration is for assembled runtime setup and wrappers; it does not
change the standalone `pycyber` wheel's bootstrap.

Core commands precede module tool directories in PATH; module directories
follow in name order for both setup and wrappers. For a `cyber_launch` module
using another runtime's `bin/commands/mainboard` wrapper, inherited
`WHEELOS_CONFIG_ROOT`, `WHEELOS_ASSET_ROOT`, and
`WHEELOS_RUNTIME_LIBRARY_PATH` are cleared before the module's own
`<environment>` is applied. Same-runtime children and other executables inherit
them normally; domain, network and clock settings remain inherited. When
switching runtimes directly in a shell, explicitly unset or set these variables
as needed; the wrappers preserve caller-supplied overrides.
Library modules use their Runtime's mainboard wrapper by default. An explicit
library executable must be absolute; a Runtime's `bin/mainboard` selects its
`bin/commands/mainboard` wrapper. Required inputs are checked against each
mainboard's final environment, not the launcher's parent environment.

`runtime_layout(required_assets = {"models/example/model": "<sha256>"},
required_configs = ["conf/example/reviewed.pb.txt"])` records reviewed
deployment requirements in `conf/runtime.json`. Before mainboard/launch starts,
required assets must exist inside the selected asset root and match SHA-256;
required config keys must exist inside an **explicit** `WHEELOS_CONFIG_ROOT`
(no fallback to shipped defaults). Traversal and escaping symlinks fail.
Recorder/monitor do not require these deployment inputs.

Focused checks:
`bazel test //runtime:materialize_runtime_test //runtime:analysis_tests //runtime:runtime_library_test`.
`fixture_package` and
`fixture_install` exercise delivery without native Cyber tools or devices.

## Cross-product acceptance

The manually dispatched
[`runtime-products` workflow](../.github/workflows/runtime-products.yml) builds
Core, Sensor Kit and FAST-LIO2 from one explicit source graph. It also assembles
Sensor Kit's and FAST-LIO2's **module** targets into a combined product; it
does not nest their standalone products.

In an already provisioned build container, set `SENSOR_KIT_ROOT`,
`FAST_LIO2_ROOT`, and `WHEELOS_DEPENDENCIES` (containing `wheelos_msgs`, `common`,
`transform`, and `hardware`), then run as the mapped non-root user:

```bash
bash scripts/testing/build_runtime_products.sh /work/assembly /work/artifacts
```

`BAZEL`, `BAZEL_REPOSITORY_CACHE`, and `BAZEL_DISK_CACHE` select an existing
pinned tool and caches. The entrypoint clears inherited loader paths for
build/test tools and refuses to overwrite artifact outputs.

On the Docker host, using the runtime image built from `docker/test.dockerfile`:

```bash
bash scripts/testing/test_runtime_products.sh \
  /work/artifacts /work/results wheelos-core-test-runtime:local
```

Only artifacts enter this network/IPC-private container. Apt installs Core
and Sensor Kit; the actual replay runs as the host UID/GID against the source
FAST-LIO2 product. A second replay loads both component libraries in one
combined-product mainboard. The driver library is loaded **without sensor
initialization**. FAST-LIO2 owns the synthetic fixture and numerical assertions:
all input scans/IMUs must arrive, matching must progress, and finite map/pose
outputs must satisfy its existing stationary-test tolerance.

The test also checks a poisoned parent config does not leak and that each
mainboard loads one copy of each common message DSO from its own product.
This establishes same-graph library ownership, not ABI compatibility between
arbitrarily built products. There is no promise of a single aggregate message
library or cross-version SONAME stability. Release qualification still needs
immutable dependency revisions without local overrides; synthetic replay does
not qualify calibration, real sensors or mapping accuracy.
