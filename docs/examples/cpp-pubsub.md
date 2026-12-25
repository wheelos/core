# C++ publish/subscribe example

Two processes exchange typed `Chatter` messages on `channel/chatter`. The
example uses the public `//cyber` convenience API and generated C++ protobuf
classes.

## Before you start

Build and activate `//:core` from the Core checkout:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Use two terminals. Start the subscriber before the publisher so discovery is
already in progress when the first message is sent.

## Run

Terminal 1 — subscriber:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/listener"
```

Terminal 2 — publisher:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/talker"
```

## Verify

The publisher logs one message per second:

```text
talker sent a message! No. 0
```

The subscriber logs the matching sequence and content:

```text
Received message seq-> 0
msgcontent->Hello, apollo!
```

Stop the publisher first, then stop the subscriber with `Ctrl+C`.

## Application flow

The example implements the basic C++ lifecycle:

1. Initialize the runtime and create a node.
2. Create a typed writer or reader for a channel.
3. Publish messages or handle them in a reader callback.
4. Wait for shutdown and release resources.

## Source

- [Publisher](https://github.com/wheelos/core/blob/main/examples/cpp/talker.cc)
- [Subscriber](https://github.com/wheelos/core/blob/main/examples/cpp/listener.cc)
- [C++ targets](https://github.com/wheelos/core/blob/main/examples/cpp/BUILD)
- [Publish/subscribe guide](../guides/pubsub-basics.md)

## Next

Continue with [service and parameter](cpp-service-parameter.md), or inspect the
channel using `cyber_channel` while the processes are running.
