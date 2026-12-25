# C++ service and parameter examples

These examples validate request/response calls and named runtime parameters.
They do not require a second process or external data.

## Before you start

Build and activate `//:core` from the Core checkout:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

## Run the service example

The service executable creates one node, one service, and one client, then sends
a request every second:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/service"
```

Successful output includes the server callback and client response:

```text
server: i am driver server
client: response: msg_id: 1
```

Stop it with `Ctrl+C`.

## Verify parameters

The parameter executable sets and reads values through a parameter server and
client. It exits after checking the expected values:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/paramserver"
```

Successful output contains:

```text
int: 1
string: test
int: 1
```

The command should exit with status `0`. A failed get or set returns a non-zero
status.

## What it demonstrates

- Services return a response to the caller.
- Clients can retry when a service is not ready.
- Parameters are named values exposed through a parameter server.

## Source

- [Service and client](https://github.com/wheelos/core/blob/main/examples/cpp/service.cc)
- [Parameter server and client](https://github.com/wheelos/core/blob/main/examples/cpp/paramserver.cc)
- [Service guide](../guides/service-client.md)
- [Parameter guide](../guides/parameter-service.md)

## Next

For multi-process collaboration, continue to the
[common component example](common-component.md).
