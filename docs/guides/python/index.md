# Python applications

`pycyber` exposes Cyber RT lifecycle, nodes, publish/subscribe channels,
services, parameters, record files, time, timers, and topology queries to
Python code.

Choose one runtime model before installing or importing the package.

## Choose a runtime model

| Use case | Model | Dependency |
| --- | --- | --- |
| Standalone Python application | Released wheel | `pip install pycyber` |
| Application built in a Bazel workspace | Bazel target | `@wheelos_core//cyber/python/pycyber:...` |
| Run repository examples | Unified source runtime | `bazel build //:core` |

Do not combine a source-tree `PYTHONPATH` with an installed wheel or another
source runtime in the same environment. Mixing them can load the Python wrapper
from one artifact and the native library or configuration from another.

## Use the released wheel

The wheel is for Linux CPython 3.10 with `protobuf>=7.36.2,<8`:

```bash
python3.10 -m pip install pycyber
```

The wheel resolves its bundled default Cyber configuration when
`WHEELOS_RUNTIME_ROOT` is not set. A minimal application is:

```python
from pycyber import cyber


def main() -> None:
    cyber.init("hello_python")
    try:
        if not cyber.ok():
            raise RuntimeError("Cyber RT initialization failed")
    finally:
        cyber.shutdown()


if __name__ == "__main__":
    main()
```

Continue with [Write an application](write-an-application.md) and
[Messages](messages.md).

## Use a Bazel target

A downstream Python target should depend on a public pycyber target:

```starlark
load("@rules_python//python:defs.bzl", "py_binary")

py_binary(
    name = "hello_python",
    srcs = ["hello_python.py"],
    deps = ["@wheelos_core//cyber/python/pycyber:cyber"],
)
```

Use the narrower public targets for the features you call. The complete list is
in the [public API contract](../../reference/api.md#supported-public-surface).

## Run repository examples

The [Python examples guide](../../examples/python.md) owns the complete
process pairing, commands, expected output, and Record target commands.

The repository examples use test protobuf messages that are not included in
the wheel. For an application, follow [Messages](messages.md) and generate
separate message classes for your own protobuf schemas.

## Lifecycle rules

Initialize Cyber once per process. Create nodes and resources with `with`
blocks when their lifetime has a clear scope, and always call `cyber.shutdown()`
in a `finally` block. Check `cyber.ok()` after initialization if startup failures
must stop the application.

See [Record files](record-files.md) for file processing and the generated
[Python API guide](../../doxy-docs/source/python-api.md) for installed-module
examples and the reference-generation workflow.
