# Topology and transport

## Before you begin

The runtime is organized around topology discovery, node/service registration, and transport.

## Relevant modules

- `cyber/service_discovery`
- `cyber/transport`
- `cyber/transport/rtps`
- `cyber/node`
- `cyber/service`

The build graph exposes these through `//cyber:cyber` and `//cyber:cyber_core`.

## Runtime model

The middleware is message-oriented:

- nodes publish and subscribe on channels
- services and clients communicate over RPC-style interfaces
- components process incoming messages in the runtime scheduler

## Transport stack

The runtime supports these transport modes (selected via `cyber/conf/cyber.pb.conf`):

- `INTRA`: same-process `shared_ptr<M>` dispatch (no serialization; `Write(const M&)` still copies once).
- `SHM`: same-host shared-memory transport (default `diff_proc` fallback for non-`PodMessage` types such as Protobuf).
- `ICEORYX`: same-host zero-copy loan/borrow transport for `PodMessage` (currently fixed 8 MiB chunk pool).
- `RTPS`: Fast DDS 2.14.6 cross-host transport (forced for `diff_host`). Default keeps multicast disabled for deterministic single-host/unicast isolation; set `CYBER_IP` plus either comma-separated `CYBER_RTPS_PEERS` (unicast discovery) or `CYBER_RTPS_MULTICAST=1` (standard SPDP multicast discovery) for multi-host/multi-container communication. Optional tuning: `CYBER_RTPS_SOCKET_BUFFER_BYTES` and `CYBER_RTPS_ASYNC_PUBLISH=1` for large fragmented payloads.
- `HYBRID` (default): combines the modes above per peer relation (`same_proc` -> `INTRA`, `diff_proc` -> `ICEORYX` for `PodMessage` / `SHM` for non-Pod types, `diff_host` -> `RTPS`).
- GPU zero-copy (`cyber/transport/nvsci`, optional `--config=cuda` / `--config=orin`): single-writer, multi-reader same-host CUDA IPC (x86_64) or `ORIN_UMA` SHM (JetPack Jetson Orin, selected automatically under `--config=cuda`) channels with fence-based ownership. `--config=orin` requires proprietary NVIDIA DRIVE OS NvSci SDK (`nvscibuf.h`, `nvscisync.h`, `libnvscibuf.so`, `libnvscisync.so`), which is not included in JetPack / L4T.

This is reflected in the build targets under `//cyber/transport` and `//cyber/transport/rtps`.

## Verify

This map is a runtime-level overview; use generated API docs for advanced implementation detail.

## Next

- [Deployment options](build-and-run.md)
- [Component development](component-development.md)
- [Generated API index](../doxy-docs/source/index.md)
