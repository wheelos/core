# Python examples

The repository includes Python Pub/Sub, service, parameter, time, and timer
examples. They demonstrate the `pycyber` lifecycle and the same node and
channel concepts as the C++ examples.

## Before you start

Build and activate the unified development runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

The packaged launcher chooses one example by name:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" --help
```

Its choices are `client`, `listener`, `parameter`, `service`, `talker`, `time`,
and `timer`.

## Run publish/subscribe

These commands require two terminals.

Terminal 1 — subscriber:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" listener
```

Terminal 2 — publisher:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" talker
```

The publisher prints each message it writes. The subscriber prints
`py:reader callback msg->` followed by the received protobuf. Start the
subscriber first and stop both processes with `Ctrl+C`.

## Run other examples

Start the blocking service in Terminal 1:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" service
```

Run the client in Terminal 2:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" client
```

The parameter example sets and reads values and exits:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" parameter
```

The time and timer examples run without another process:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" time
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" timer
```

## Record examples

The unified launcher does not include the Record examples. Run those Bazel
targets directly from the Core checkout:

```bash
bazel run //examples/pycyber:record
bazel run //examples/pycyber:record_channel_info -- /tmp/test_writer.record
bazel run //examples/pycyber:record_trans -- /tmp/test_writer.record /tmp/copied.record
```

These targets use repository test messages and are source-tree examples. They
are not part of the `pycyber` wheel.

## Use Python outside the checkout

For a standalone application, install the `pycyber` wheel. A wheel application
must provide its own generated message classes instead of importing the
repository's test protobuf modules. See:

- [Python applications](../guides/python/index.md)
- [Writing a Python application](../guides/python/write-an-application.md)
- [Messages and schemas](../guides/python/messages.md)

## Source

- [Example launcher](https://github.com/wheelos/core/blob/main/examples/pycyber/example.py)
- [Publisher](https://github.com/wheelos/core/blob/main/examples/pycyber/talker.py)
- [Subscriber](https://github.com/wheelos/core/blob/main/examples/pycyber/listener.py)
- [Record example](https://github.com/wheelos/core/blob/main/examples/pycyber/record.py)

## Next

Use [runtime tools](../guides/tools/index.md) to inspect the
same channels from a shell while the Python processes run.
