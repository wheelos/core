# Write a Python application

This guide uses a generated protobuf class and the public `pycyber` API. It
does not depend on repository test messages.

## Prerequisites

Install `pycyber` as described in [Python applications](index.md), or add the
appropriate Bazel public target to your Python target.

Generate a Python message module from your own `.proto` file as described in
[Messages](messages.md). The examples below import `Chatter` from
`customer_pb2`.

## Publish messages

```python
from pycyber import cyber
from customer_pb2 import Chatter


def main() -> None:
    cyber.init("customer_talker")
    try:
        if not cyber.ok():
            raise RuntimeError("Cyber RT initialization failed")

        with cyber.Node("talker") as node:
            with node.create_writer(
                "/customer/chatter",
                Chatter,
                qos_depth=1,
            ) as writer:
                for seq in range(3):
                    writer.write(Chatter(content="hello", seq=seq))
    finally:
        cyber.shutdown()


if __name__ == "__main__":
    main()
```

Creating the writer registers the protobuf file descriptor automatically. The
publisher can therefore interoperate with another Python process or a C++
process compiled with the same message definition.

## Subscribe to messages

Run the subscriber before the publisher:

```python
from pycyber import cyber
from customer_pb2 import Chatter


def on_message(message: Chatter) -> None:
    print(message.seq, message.content)


def main() -> None:
    cyber.init("customer_listener")
    try:
        with cyber.Node("listener") as node:
            node.create_reader(
                "/customer/chatter",
                Chatter,
                on_message,
            )
            node.spin()
    finally:
        cyber.shutdown()


if __name__ == "__main__":
    main()
```

`create_reader` deserializes the protobuf before invoking the callback. Use
`create_rawdata_reader` only when the application needs the encoded payload.

## Call a service

Create a service and a client with the same request and response type:

```python
def handle(request: Chatter) -> Chatter:
    return Chatter(content="reply", seq=request.seq + 1)


service = node.create_service(
    "/customer/echo",
    Chatter,
    Chatter,
    handle,
)
client = node.create_client(
    "/customer/echo",
    Chatter,
    Chatter,
)
response = client.send_request(Chatter(content="request", seq=1))
```

Start the service process before sending the request. `send_request` returns
`None` when the transport produces an empty response.

## Use parameters, timers, and time

Use the public `parameter`, `cyber_timer`, and `cyber_time` modules:

```python
from pycyber import cyber_timer, parameter

with parameter.Parameter("sample_rate", 10.0) as param:
    value = param.as_double()

def on_timer() -> None:
    print("timer fired")

with cyber_timer.Timer(100, on_timer, oneshot=False) as timer:
    timer.start()
```

See the repository examples for complete lifecycle handling:

- [`examples/pycyber/talker.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/talker.py)
- [`examples/pycyber/listener.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/listener.py)
- [`examples/pycyber/service.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/service.py)
- [`examples/pycyber/client.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/client.py)
- [`examples/pycyber/parameter.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/parameter.py)
- [`examples/pycyber/timer.py`](https://github.com/wheelos/core/blob/main/examples/pycyber/timer.py)

The repository examples use test protobuf types. Reuse their structure with
your own generated message classes in a customer application.

## Verify interoperability

With both applications running, use the runtime tools:

```bash
cyber_node list
cyber_channel list
cyber_channel echo --once /customer/chatter
cyber_service list
```

Start with `cyber_node list` if discovery is missing, then check channel traffic
and service registration. See [Inspect the runtime](../tools/inspect-runtime.md).
