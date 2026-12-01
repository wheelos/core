# Python Quick Start

This guide covers both standalone `pip install pycyber` usage and running the
repository Python examples inside a unified Core runtime.

## Option 1: Standalone `pip install pycyber`

Install the `pycyber` wheel (or build from `packaging/pycyber`):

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

Run directly with Python; `pycyber` uses its bundled default `conf/cyber.pb.conf`
automatically when `WHEELOS_RUNTIME_ROOT` is not overridden:

```bash
python3 my_demo.py
```

## Option 2: Unified runtime and repository examples

Inside the Core Ubuntu container, activate the CPU example runtime once:

```bash
use-runtime //examples:runtime
example time
```

The repository includes examples under `cyber/python/cyber_py3/examples` for:

- talker
- listener
- service
- client
- parameter
- record
- timer
- time

## Example commands (across container terminals)

```bash
example listener
example talker
example service
example client
example parameter
```

Legacy `from cyber.python.cyber_py3 import cyber` imports remain supported via
a compatibility shim during migration.

## Repository references

- `cyber/python/README.md`
- `cyber/python/pycyber/`
- `cyber/python/cyber_py3/examples/*.py`
- `packaging/pycyber/README.md`

## Best practices

- Initialize once per process
- Shut down cleanly
- Use explicit logging for debugging
- Prefer the repository examples as templates

## Next steps

- [Publish/Subscribe Basics](pubsub-basics.md)
- [Service and client](service-client.md)
- [Parameter service](parameter-service.md)
- [Zero-copy and sensor data](zero-copy-and-sensor-data.md)
