# Parameter Service

The parameter service is used for runtime configuration and dynamic system settings.

## Use cases

- Driver configuration
- Calibration values
- Runtime tuning
- Global platform settings

## Python reference

- `examples/pycyber/parameter.py`
- `cyber/python/pycyber/parameter.py`

## Typical workflow

1. Start the parameter service
2. Register or update parameters
3. Query parameter values
4. Use the values in components

## Example usage

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" parameter
```

## Common patterns

- Read a parameter at startup
- Refresh parameter values during runtime
- Use a parameter update mechanism for reconfiguration

## Notes

Parameter services are ideal when configuration should be centralized and updated without rebuilding the whole application.

## Next steps

- [Record and replay](record-and-replay.md)
- [Python quick start](python-quickstart.md)
- [Zero-copy and sensor data](zero-copy-and-sensor-data.md)
