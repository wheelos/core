# Parameter service

A parameter server exposes named typed values through a Cyber node. A
parameter client addresses that node and can set, get, or list its values.

Use parameters for small runtime configuration such as limits, calibration
values, mode selection, and tunables. Use channels for high-rate data.

## Parameter model

The node hosting the parameter server identifies the server. Clients must use
that exact node name.

Supported parameter values include strings, booleans, signed integers, and
floating-point values. The C++ example uses one node to create both a
parameter server and client, then checks these operations:

1. set a parameter through the server;
2. get it through the server;
3. set and get another value through the client;
4. verify that the server still sees its original value.

## Run the C++ example

Build and activate the development runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Run:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/paramserver"
```

Success produces `int: 1`, `string: test`, and `int: 1`, then exits with
status `0`. A failed set or get logs an error and exits non-zero.

## Run the Python example

The Python example uses the node name `global_parameter_service`, creates a
server and client on that node, sets three values, and prints the client and
server parameter lists:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" parameter
```

The process should print a parameter-list length of three and values named
`author_name`, `author_age`, and `author_score`.

## Practices

- Use stable, descriptive names within a defined namespace.
- Keep parameter payloads small and typed.
- Validate values before applying them to control loops.
- Treat updates as runtime changes that may require atomic application by the
  consumer.
- Keep large arrays, images, and high-frequency streams on channels.

## Source

- [C++ parameter example](https://github.com/wheelos/core/blob/main/examples/cpp/paramserver.cc)
- [Python parameter example](https://github.com/wheelos/core/blob/main/examples/pycyber/parameter.py)
- [C++ service and parameter walkthrough](../examples/cpp-service-parameter.md)
- [Communication model](../concepts/communication.md)
