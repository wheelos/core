# pycyber

`pycyber` provides the WheelOS Cyber RT Python bindings for both `pip install`
and Bazel consumers.

## Install via pip

```bash
python3 -m pip install pycyber
```

Save the following as `my_demo.py`:

```python
#!/usr/bin/env python3

from pycyber import cyber


def main() -> None:
    cyber.init("my_demo")
    try:
        if not cyber.ok():
            raise RuntimeError("Cyber RT initialization failed")
    finally:
        cyber.shutdown()


if __name__ == "__main__":
    main()
```

Run directly with Python; the wheel resolves its bundled default configuration
automatically when `WHEELOS_RUNTIME_ROOT` is not overridden:

```bash
python3 my_demo.py
```

## Consume from Bazel

Depend on `@wheelos_core//cyber/python/pycyber:cyber`:

```python
load("@rules_python//python:defs.bzl", "py_binary")

py_binary(
    name = "my_demo",
    srcs = ["my_demo.py"],
    deps = ["@wheelos_core//cyber/python/pycyber:cyber"],
)
```

Legacy `from cyber.python.cyber_py3 import cyber` imports remain supported via a
compatibility shim during migration. See `cyber/python/cyber_py3/examples/` for
publisher, subscriber, service, timer, and record examples.
