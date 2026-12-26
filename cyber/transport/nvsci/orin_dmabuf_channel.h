// Copyright 2026 WheelOS. All Rights Reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef CYBER_TRANSPORT_NVSCI_ORIN_DMABUF_CHANNEL_H_
#define CYBER_TRANSPORT_NVSCI_ORIN_DMABUF_CHANNEL_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

struct NvBufSurface;

namespace apollo {
namespace cyber {
namespace transport {

// True zero-copy cross-process NVMM DMA-BUF frame view for Jetson Orin
// (JetPack / L4T R36.x, no DriveOS / NvSci SDK required).
// Discrete PCIe GPUs continue to use CUDA_IPC via GpuWriter / GpuReader.
struct OrinDmabufFrameView {
  uint32_t slot_id = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t color_format = 0;
  uint32_t layout = 0;
  uint64_t seq_num = 0;
  uint64_t pts_ns = 0;
  uint64_t capture_realtime_ns = 0;
  uint64_t capture_monotonic_ns = 0;
  // CUDA handle aliases typed as opaque values so this header stays usable
  // without forcing CUDA headers into non-Orin compilation units.
  uint64_t y_texture = 0;
  void* y_array = nullptr;
  void* uv_array = nullptr;
  void* y_pitch_ptr = nullptr;
  uint32_t pitch = 0;
  bool is_block_linear = false;
};

struct OrinDmabufPublisherStats {
  uint64_t sent_frames = 0;
  uint64_t acks_received = 0;
  uint64_t no_client_drops = 0;
  uint64_t busy_drops = 0;
  uint64_t register_events = 0;
  uint64_t send_errors = 0;
  uint64_t active_in_flight = 0;
  bool client_connected = false;
};

// Exports NVMM DMA-BUF FDs once per pool slot via AF_UNIX SOCK_SEQPACKET +
// SCM_RIGHTS, then sends only compact frame headers with zero payload copy.
// Holds |keep_alive| until the consumer acknowledges reading that seq_num.
class OrinDmabufPublisher {
 public:
  explicit OrinDmabufPublisher(std::string socket_path,
                               size_t max_in_flight = 2);
  ~OrinDmabufPublisher();

  OrinDmabufPublisher(const OrinDmabufPublisher&) = delete;
  OrinDmabufPublisher& operator=(const OrinDmabufPublisher&) = delete;

  bool Start();
  void Stop();
  // Drops all cached FD-to-slot mappings so reallocated buffers with reused FD
  // integers are re-exported on next Publish().
  void ResetSlots();
  // Reaps any pending consumer ACKs and releases completed keep_alive handles.
  void DrainAcks();
  bool Publish(const NvBufSurface* surface, std::shared_ptr<void> keep_alive,
               uint64_t pts_ns, uint64_t capture_realtime_ns,
               uint64_t capture_monotonic_ns);
  OrinDmabufPublisherStats stats() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Imports producer DMA-BUF FDs once per slot with NvBufSurfaceImport +
// NvBufSurfaceMapEglImage + cuGraphicsEGLRegisterImage and invokes |callback|
// with the persistent zero-copy GPU view for every frame.
//
// SYNCHRONIZATION CONTRACT:
// FrameAckMsg is sent immediately after |callback| returns. Any consumer that
// submits asynchronous CUDA work against |view| MUST synchronize its stream
// before returning from |callback|; otherwise the producer may release
// |keep_alive| and recycle the underlying NVMM surface while the kernel reads.
class OrinDmabufSubscriber {
 public:
  using FrameCallback = std::function<void(const OrinDmabufFrameView&)>;

  OrinDmabufSubscriber(std::string socket_path, FrameCallback callback);
  ~OrinDmabufSubscriber();

  OrinDmabufSubscriber(const OrinDmabufSubscriber&) = delete;
  OrinDmabufSubscriber& operator=(const OrinDmabufSubscriber&) = delete;

  bool Connect(uint32_t timeout_ms = 10000);
  void Stop();
  bool is_connected() const;
  uint64_t frames_received() const;
  uint64_t slot_imports() const;
  uint64_t missing_slot_drops() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace transport
}  // namespace cyber
}  // namespace apollo

#endif  // CYBER_TRANSPORT_NVSCI_ORIN_DMABUF_CHANNEL_H_
