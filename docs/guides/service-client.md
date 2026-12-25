# Service and client

A service handles request/response calls by name. A client sends one typed
request and receives one typed response from the matching service.

Use a service for commands, queries, and short control interactions where the
caller needs a result. Use [publish/subscribe](pubsub-basics.md) for continuous
streams.

## Application flow

The service side:

1. initializes Cyber and creates an owning node;
2. registers a service with a name, request type, response type, and callback;
3. keeps the process running while it should accept requests;
4. returns a response or an explicit error result.

The client side:

1. initializes Cyber and creates a node;
2. creates a client with the same service name and request/response types;
3. sends a request and handles the response or failure;
4. applies a timeout or retry policy appropriate to the operation.

Both endpoints must agree on the service name and protobuf types.

## Run the Python example

Build and activate the development runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Start the service in Terminal 1:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" service
```

In Terminal 2, run the client:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" client
```

The service prints each request under `get Request`. The client prints a
response containing `svr: Hello client!` and an incremented sequence number.
Stop both processes with `Ctrl+C`.

Inspect the service with a runtime tool:

```bash
cyber_service list
cyber_service info server_01
```

## Source

- [Python service](https://github.com/wheelos/core/blob/main/examples/pycyber/service.py)
- [Python client](https://github.com/wheelos/core/blob/main/examples/pycyber/client.py)
- [C++ service example](https://github.com/wheelos/core/blob/main/examples/cpp/service.cc)
- [C++ service walkthrough](../examples/cpp-service-parameter.md)
- [Python application guide](python/write-an-application.md)

## Practices

- Keep requests and responses compact.
- Return an explicit status or error field for operational failures.
- Set timeouts in callers that cannot wait indefinitely.
- Design operations to be safe to retry or provide a request identifier.
- Do not model a busy data stream as a sequence of RPC calls.
