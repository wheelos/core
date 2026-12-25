# Zero-copy and GPU examples

WheelOS Core has two distinct borrowed-memory paths:

- The CPU POD example uses `PodMessage` loans and borrowed message views.
- The GPU example transfers slot descriptors and synchronization fences so
  consumers use device buffers without copying image payloads through CPU
  message buffers.

Do not treat them as interchangeable. Start with the CPU example to validate
the runtime and the software interface.

## CPU POD example

`//:core` already contains the CPU example:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Start the subscriber first in Terminal 1:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/zero_copy/pod_image_subscriber"
```

Start the publisher in Terminal 2:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/zero_copy/pod_image_publisher"
```

The publisher waits for a reader and sends ten image frames by default. The
subscriber prints one line per frame:

```text
image frame=0 bytes=6220800 borrowed=true
```

Stop the subscriber with `Ctrl+C` after the frames arrive.

The publisher accepts `--channel=<name>`, `--bytes=<size>`, and
`--count=<frames>`. The subscriber accepts the same channel option.

## GPU example

GPU transport requires the CUDA host and GPU-container setup in the
[GPU guide](../guides/gpu-zero-copy.md#prerequisites). Build the separate
runtime product inside that GPU container:

```bash
bazel build --config=cuda //examples/gpu:gpu_runtime
source bazel-bin/examples/gpu/gpu_runtime/bin/setup.bash
```

Start the listener in Terminal 1 before the talker:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/gpu_examples/gpu_listener"
```

In a second host terminal, enter the same GPU container and activate the same
runtime product:

```bash
CORE_USE_GPU=true bash docker/enter_container.sh
source bazel-bin/examples/gpu/gpu_runtime/bin/setup.bash
```

Start the talker in Terminal 2:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/gpu_examples/gpu_talker"
```

The talker publishes 1920 x 1080 RGB8 frames at 10 Hz. The listener validates
the received pattern on its CUDA stream and reports every 100 frames. Stop the
talker before the listener.

The GPU runtime also contains an image-to-inference example. Follow the
[GPU zero-copy guide](../guides/gpu-zero-copy.md) before changing slot counts,
streams, ownership, backpressure, or shutdown order.

## Source

- [CPU POD publisher](https://github.com/wheelos/core/blob/main/examples/zero_copy/pod_image_publisher.cc)
- [CPU POD subscriber](https://github.com/wheelos/core/blob/main/examples/zero_copy/pod_image_subscriber.cc)
- [GPU talker and listener](https://github.com/wheelos/core/tree/main/examples/gpu)
- [Zero-copy and sensor data](../guides/zero-copy-and-sensor-data.md)
- [GPU zero-copy guide](../guides/gpu-zero-copy.md)

## Next

Use the [runtime packaging guide](../development/runtime-packaging.md) to place
an application that uses borrowed-memory transport into its own product.
