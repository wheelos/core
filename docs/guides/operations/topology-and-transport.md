# Topology and transport runtime

## Before you begin

The runtime is organized around topology discovery, node/service registration, and transport.

## Relevant modules

- `cyber/service_discovery`
- `cyber/transport`
- `cyber/transport/rtps`
- `cyber/node`
- `cyber/service`

External applications consume the public convenience target `//cyber:cyber`.
The implementation includes `//cyber:cyber_core`, but that target is not an
external API.

## Runtime model

The middleware is message-oriented:

- nodes publish and subscribe on channels
- services and clients communicate over RPC-style interfaces
- components process incoming messages in the runtime scheduler

## Transport stack

The runtime supports these transport modes (selected via `cyber/conf/cyber.pb.conf`):

- `INTRA`: same-process `shared_ptr<M>` dispatch (no serialization; `Write(const M&)` still copies once).
- `SHM`: same-host shared-memory transport (default `diff_proc` fallback for non-`PodMessage` types such as Protobuf).
- `ICEORYX`: same-host zero-copy loan/borrow transport for `PodMessage`. The embedded RouDi defaults to 8 MiB chunks with 16 chunks and supports `CYBER_ICEORYX_MEMPOOL_CHUNK_SIZE` and `CYBER_ICEORYX_MEMPOOL_CHUNK_COUNT` overrides.
- `RTPS`: Fast DDS 2.14.6 cross-host transport (forced for `diff_host`). Default keeps multicast disabled for deterministic single-host/unicast isolation; set `CYBER_IP` plus either comma-separated `CYBER_RTPS_PEERS` (unicast discovery) or `CYBER_RTPS_MULTICAST=1` (standard SPDP multicast discovery) for multi-host/multi-container communication. Optional tuning: `CYBER_RTPS_SOCKET_BUFFER_BYTES` and `CYBER_RTPS_ASYNC_PUBLISH=1` for large fragmented payloads.
- `HYBRID` (default): combines the modes above per peer relation (`same_proc` -> `INTRA`, `diff_proc` -> `ICEORYX` for `PodMessage` / `SHM` for non-Pod types, `diff_host` -> `RTPS`).
- GPU zero-copy (public API under `cyber/gpu`, optional `--config=cuda` / `--config=orin`): single-writer, multi-reader same-host CUDA IPC (x86_64) or `ORIN_UMA` SHM (JetPack Jetson Orin, selected automatically under `--config=cuda`) channels with fence-based ownership. The NVSci backend under `cyber/transport/nvsci` is an implementation detail. `--config=orin` requires proprietary NVIDIA DRIVE OS NvSci SDK (`nvscibuf.h`, `nvscisync.h`, `libnvscibuf.so`, `libnvscisync.so`), which is not included in JetPack / L4T.

Applications that need transport-specific GPU types should depend on the
public targets in `//cyber/gpu`.

## Verify

This map is a runtime-level overview; use the API guides for advanced
implementation detail.

## Next

- [Choose your path](../../getting-started/installation.md)
- [Component development](../../development/component-development.md)
- [Public API contract](../../reference/api.md)
