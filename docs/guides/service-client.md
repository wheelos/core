# Service and Client

This guide shows how to define a service and call it from a client process.

## Use cases

- Request/response communication
- Remote procedure calls
- Control and query patterns

## Repository references

- `examples/pycyber/service.py`
- `examples/pycyber/client.py`
- `examples/service.cc`

## Concept

A service exposes a callable API, and a client sends a request and receives a response.

## Python example flow

```bash
bazel build //examples:robot
source bazel-bin/examples/robot/bin/setup.bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" service
# In a second container terminal:
source /workspace/bazel-bin/examples/robot/bin/setup.bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" client
```

If you are running from a Bazel-built environment, use the repository entry points or the target-specific Bazel flow for your build.

## Typical service pattern

1. Initialize Cyber RT
2. Register the service
3. Wait for client requests
4. Process the request
5. Return the response

## Typical client pattern

1. Initialize Cyber RT
2. Create a client handle
3. Send a request
4. Receive and inspect the response
5. Handle errors and timeouts

## Best practices

- Keep request payloads compact
- Use explicit status or error returns
- Validate timeouts in production systems

## Next steps

- [Parameter service](parameter-service.md)
- [Record and replay](record-and-replay.md)
- [Zero-copy and sensor data](zero-copy-and-sensor-data.md)
