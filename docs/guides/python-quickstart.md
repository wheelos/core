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

Inside the Core Ubuntu container, build the single development runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" time
```

The repository includes examples under `examples/pycyber` for:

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
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" listener
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" talker
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" service
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" client
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" parameter
```

## Repository references

- `cyber/python/README.md`
- `cyber/python/pycyber/`
- `examples/pycyber/*.py`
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
