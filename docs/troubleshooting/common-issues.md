# Common issues

## `cyber_launch` or `mainboard` is not found

Load the runtime environment before running the native tools:

```bash
source /opt/wheelos/core/bin/setup.bash
```

If you are running from a source checkout inside the Core container instead of
the installed bundle, activate a runtime once:

```bash
use-runtime //examples:runtime
```

## Bazel build dependencies are missing

For source builds, enter the Core Ubuntu container as described in
[source build and run](../guides/source-build-and-run.md). If a tool is
missing inside the container, check the container image and build output
before changing host dependencies.

## Example build fails

Build the specific example first:

```bash
bazel build --config=ci //examples:runtime
```

## The component does not start or cannot find the shared library

The DAG loads the library from the selected runtime's
`lib/components/<module>/` directory (for example,
`lib/components/common_component_example/`). Confirm that the example product
is active (`use-runtime //examples:runtime` or `source .../bin/setup.bash`), or
qualify duplicate filenames in the DAG as `<module>/<libname>.so`.

## Logger output is missing

Set the log environment before starting the example:

```bash
export GLOG_alsologtostderr=1
```

## Related guides

- [Installation guide](../getting-started/installation.md)
- [Quick start](../getting-started/quickstart.md)
