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

#include "cyber/transport/nvsci/orin_dmabuf_channel.h"

#include <utility>

#if defined(CYBER_USE_ORIN_DMABUF)
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <cuda.h>
#include <cudaEGL.h>
#include <cuda_runtime.h>
#include <nvbufsurface.h>
#endif

namespace apollo {
namespace cyber {
namespace transport {

#if defined(CYBER_USE_ORIN_DMABUF)

namespace {

constexpr size_t kMaxRegisteredSlots = 32;

enum class MsgType : uint32_t {
  kRegisterSlot = 1,
  kFrameNotify = 2,
  kFrameAck = 3,
};

enum class SendStatus : uint8_t {
  kOk = 0,
  kWouldBlock = 1,
  kError = 2,
};

struct RegisterSlotMsg {
  uint32_t type = static_cast<uint32_t>(MsgType::kRegisterSlot);
  uint32_t slot_id = 0;
  NvBufSurfaceMapParams map_params{};
};

struct FrameNotifyMsg {
  uint32_t type = static_cast<uint32_t>(MsgType::kFrameNotify);
  uint32_t slot_id = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t color_format = 0;
  uint32_t layout = 0;
  uint64_t seq_num = 0;
  uint64_t pts_ns = 0;
  uint64_t capture_realtime_ns = 0;
  uint64_t capture_monotonic_ns = 0;
};

struct FrameAckMsg {
  uint32_t type = static_cast<uint32_t>(MsgType::kFrameAck);
  uint32_t slot_id = 0;
  uint64_t seq_num = 0;
};

struct SlotIdentity {
  uint32_t slot_id = 0;
  uint32_t gpu_id = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t color_format = 0;
  uint32_t layout = 0;
  uint64_t last_used_seq = 0;

  bool Matches(uint32_t other_gpu_id, const NvBufSurfaceParams& p) const {
    return gpu_id == other_gpu_id && width == p.width && height == p.height &&
           color_format == static_cast<uint32_t>(p.colorFormat) &&
           layout == static_cast<uint32_t>(p.layout);
  }
};

SendStatus SendWithOptionalFd(int sock, const void* payload, size_t size,
                              int fd) {
  struct msghdr msg{};
  struct iovec iov{const_cast<void*>(payload), size};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  char cmsg_buf[CMSG_SPACE(sizeof(int))] = {};
  if (fd >= 0) {
    msg.msg_control = cmsg_buf;
    msg.msg_controllen = sizeof(cmsg_buf);
    struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cmsg), &fd, sizeof(int));
  }
  const ssize_t sent = ::sendmsg(sock, &msg, MSG_NOSIGNAL | MSG_DONTWAIT);
  if (sent == static_cast<ssize_t>(size)) {
    return SendStatus::kOk;
  }
  if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    return SendStatus::kWouldBlock;
  }
  return SendStatus::kError;
}

ssize_t RecvWithOptionalFd(int sock, void* payload, size_t max_size, int* fd,
                           int flags, bool* truncated) {
  if (fd != nullptr) {
    *fd = -1;
  }
  if (truncated != nullptr) {
    *truncated = false;
  }
  struct msghdr msg{};
  struct iovec iov{payload, max_size};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  char cmsg_buf[CMSG_SPACE(sizeof(int) * 4)] = {};
  msg.msg_control = cmsg_buf;
  msg.msg_controllen = sizeof(cmsg_buf);
  const ssize_t n = ::recvmsg(sock, &msg, flags);
  if (n <= 0) {
    return n;
  }
  if (truncated != nullptr && (msg.msg_flags & MSG_CTRUNC)) {
    *truncated = true;
  }
  for (struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr;
       cmsg = CMSG_NXTHDR(&msg, cmsg)) {
    if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
      const size_t data_len = cmsg->cmsg_len - CMSG_LEN(0);
      const size_t fd_count = data_len / sizeof(int);
      const int* fds = reinterpret_cast<const int*>(CMSG_DATA(cmsg));
      for (size_t i = 0; i < fd_count; ++i) {
        if (fd != nullptr && *fd < 0) {
          *fd = fds[i];
        } else if (fds[i] >= 0) {
          ::close(fds[i]);
        }
      }
    }
  }
  return n;
}

bool EnsureCudaContext(int gpu_id) {
  thread_local int bound_gpu = -1;
  if (bound_gpu == gpu_id) {
    return true;
  }
  if (cudaSetDevice(gpu_id) != cudaSuccess ||
      cudaFree(nullptr) != cudaSuccess) {
    return false;
  }
  bound_gpu = gpu_id;
  return true;
}

bool MakeUnixAddress(const std::string& path, sockaddr_un* addr) {
  if (addr == nullptr || path.empty() || path.size() >= sizeof(addr->sun_path)) {
    return false;
  }
  std::memset(addr, 0, sizeof(*addr));
  addr->sun_family = AF_UNIX;
  std::strncpy(addr->sun_path, path.c_str(), sizeof(addr->sun_path) - 1);
  return true;
}

}  // namespace

struct OrinDmabufPublisher::Impl {
  Impl(std::string path, size_t max_inflight)
      : socket_path(std::move(path)), max_in_flight(max_inflight) {}

  void CloseClientLocked() {
    if (client_fd >= 0) {
      ::close(client_fd);
      client_fd = -1;
    }
    in_flight.clear();
    fd_to_slot.clear();
    next_slot_id = 0;
  }

  void DrainAcksLocked() {
    if (client_fd < 0) {
      return;
    }
    while (true) {
      FrameAckMsg ack{};
      const ssize_t n = ::recv(client_fd, &ack, sizeof(ack), MSG_DONTWAIT);
      if (n == static_cast<ssize_t>(sizeof(ack)) &&
          ack.type == static_cast<uint32_t>(MsgType::kFrameAck)) {
        in_flight.erase(ack.seq_num);
        ++acks_received;
        continue;
      }
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        CloseClientLocked();
      }
      break;
    }
  }

  void TryAcceptLocked() {
    if (listen_fd < 0 || client_fd >= 0) {
      return;
    }
    const int fd =
        ::accept4(listen_fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd >= 0) {
      client_fd = fd;
      fd_to_slot.clear();
      in_flight.clear();
      next_slot_id = 0;
    }
  }

  std::string socket_path;
  size_t max_in_flight = 2;
  mutable std::mutex mutex;
  int listen_fd = -1;
  int client_fd = -1;
  uint32_t next_slot_id = 0;
  uint64_t next_seq = 0;
  std::unordered_map<uint64_t, SlotIdentity> fd_to_slot;
  std::unordered_map<uint64_t, std::shared_ptr<void>> in_flight;
  uint64_t sent_frames = 0;
  uint64_t acks_received = 0;
  uint64_t no_client_drops = 0;
  uint64_t busy_drops = 0;
  uint64_t register_events = 0;
  uint64_t send_errors = 0;

  std::unordered_map<uint64_t, SlotIdentity>::iterator FindOldestSlotLocked() {
    auto oldest = fd_to_slot.begin();
    for (auto it = fd_to_slot.begin(); it != fd_to_slot.end(); ++it) {
      if (it->second.last_used_seq < oldest->second.last_used_seq) {
        oldest = it;
      }
    }
    return oldest;
  }
};

OrinDmabufPublisher::OrinDmabufPublisher(std::string socket_path,
                                         size_t max_in_flight)
    : impl_(std::make_unique<Impl>(std::move(socket_path), max_in_flight)) {}

OrinDmabufPublisher::~OrinDmabufPublisher() { Stop(); }

bool OrinDmabufPublisher::Start() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->listen_fd >= 0) {
    return true;
  }
  sockaddr_un addr{};
  if (!MakeUnixAddress(impl_->socket_path, &addr)) {
    return false;
  }
  ::unlink(impl_->socket_path.c_str());
  const int fd =
      ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    return false;
  }
  if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(fd, 1) != 0) {
    ::close(fd);
    ::unlink(impl_->socket_path.c_str());
    return false;
  }
  impl_->listen_fd = fd;
  return true;
}

void OrinDmabufPublisher::Stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->CloseClientLocked();
  if (impl_->listen_fd >= 0) {
    ::close(impl_->listen_fd);
    impl_->listen_fd = -1;
  }
  ::unlink(impl_->socket_path.c_str());
}

void OrinDmabufPublisher::ResetSlots() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->fd_to_slot.clear();
  impl_->next_slot_id = 0;
}

void OrinDmabufPublisher::DrainAcks() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->DrainAcksLocked();
}

bool OrinDmabufPublisher::Publish(const NvBufSurface* surface,
                                  std::shared_ptr<void> keep_alive,
                                  uint64_t pts_ns,
                                  uint64_t capture_realtime_ns,
                                  uint64_t capture_monotonic_ns) {
  if (surface == nullptr || surface->numFilled == 0 ||
      surface->surfaceList == nullptr ||
      surface->memType != NVBUF_MEM_SURFACE_ARRAY) {
    return false;
  }
  const NvBufSurfaceParams& params = surface->surfaceList[0];

  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->TryAcceptLocked();
  impl_->DrainAcksLocked();
  if (impl_->client_fd < 0) {
    ++impl_->no_client_drops;
    return false;
  }
  if (impl_->in_flight.size() >= impl_->max_in_flight) {
    ++impl_->busy_drops;
    return false;
  }

  const uint64_t dmabuf_fd = params.bufferDesc;
  const uint64_t seq = impl_->next_seq;
  auto it = impl_->fd_to_slot.find(dmabuf_fd);
  uint32_t slot_id = 0;
  const bool cache_hit =
      it != impl_->fd_to_slot.end() && it->second.Matches(surface->gpuId, params);
  if (!cache_hit) {
    RegisterSlotMsg reg{};
    if (NvBufSurfaceGetMapParams(const_cast<NvBufSurface*>(surface), 0,
                                 &reg.map_params) != 0) {
      ++impl_->send_errors;
      return false;
    }
    const int export_fd = static_cast<int>(reg.map_params.fd);
    if (export_fd < 0) {
      ++impl_->send_errors;
      return false;
    }

    auto evict_it = impl_->fd_to_slot.end();
    bool advance_next_slot = false;
    if (it != impl_->fd_to_slot.end()) {
      slot_id = it->second.slot_id;
    } else if (impl_->fd_to_slot.size() >= kMaxRegisteredSlots) {
      evict_it = impl_->FindOldestSlotLocked();
      slot_id = evict_it->second.slot_id;
    } else {
      slot_id = impl_->next_slot_id;
      advance_next_slot = true;
    }
    reg.slot_id = slot_id;
    const SendStatus rs =
        SendWithOptionalFd(impl_->client_fd, &reg, sizeof(reg), export_fd);
    if (rs == SendStatus::kWouldBlock) {
      ++impl_->busy_drops;
      return false;
    }
    if (rs != SendStatus::kOk) {
      ++impl_->send_errors;
      impl_->CloseClientLocked();
      return false;
    }
    // Commit slot map mutation only after RegisterSlotMsg succeeds.
    if (evict_it != impl_->fd_to_slot.end()) {
      impl_->fd_to_slot.erase(evict_it);
    }
    if (advance_next_slot) {
      ++impl_->next_slot_id;
    }
    impl_->fd_to_slot[dmabuf_fd] = SlotIdentity{
        slot_id,
        surface->gpuId,
        params.width,
        params.height,
        static_cast<uint32_t>(params.colorFormat),
        static_cast<uint32_t>(params.layout),
        seq};
    ++impl_->register_events;
  } else {
    slot_id = it->second.slot_id;
    it->second.last_used_seq = seq;
  }

  FrameNotifyMsg notify{};
  notify.slot_id = slot_id;
  notify.width = params.width;
  notify.height = params.height;
  notify.color_format = static_cast<uint32_t>(params.colorFormat);
  notify.layout = static_cast<uint32_t>(params.layout);
  notify.seq_num = seq;
  notify.pts_ns = pts_ns;
  notify.capture_realtime_ns = capture_realtime_ns;
  notify.capture_monotonic_ns = capture_monotonic_ns;

  impl_->in_flight.emplace(notify.seq_num, std::move(keep_alive));
  const SendStatus ns =
      SendWithOptionalFd(impl_->client_fd, &notify, sizeof(notify), -1);
  if (ns != SendStatus::kOk) {
    impl_->in_flight.erase(notify.seq_num);
    if (ns == SendStatus::kWouldBlock) {
      ++impl_->busy_drops;
    } else {
      ++impl_->send_errors;
      impl_->CloseClientLocked();
    }
    return false;
  }
  ++impl_->next_seq;
  ++impl_->sent_frames;
  return true;
}

OrinDmabufPublisherStats OrinDmabufPublisher::stats() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  OrinDmabufPublisherStats s;
  s.sent_frames = impl_->sent_frames;
  s.acks_received = impl_->acks_received;
  s.no_client_drops = impl_->no_client_drops;
  s.busy_drops = impl_->busy_drops;
  s.register_events = impl_->register_events;
  s.send_errors = impl_->send_errors;
  s.active_in_flight = impl_->in_flight.size();
  s.client_connected = (impl_->client_fd >= 0);
  return s;
}

struct OrinDmabufSubscriber::Impl {
  struct ImportedSlot {
    int dmabuf_fd = -1;
    int gpu_id = 0;
    NvBufSurface* surface = nullptr;
    CUgraphicsResource egl_resource = nullptr;
    CUeglFrame egl_frame{};
    cudaTextureObject_t y_tex = 0;
  };

  Impl(std::string path, FrameCallback cb)
      : socket_path(std::move(path)), callback(std::move(cb)) {}

  void DestroySlot(ImportedSlot* s) {
    if (s == nullptr) {
      return;
    }
    EnsureCudaContext(s->gpu_id);
    if (s->y_tex != 0) {
      cudaDestroyTextureObject(s->y_tex);
      s->y_tex = 0;
    }
    if (s->egl_resource != nullptr) {
      cuGraphicsUnregisterResource(s->egl_resource);
      s->egl_resource = nullptr;
    }
    if (s->surface != nullptr) {
      if (s->surface->surfaceList != nullptr &&
          s->surface->surfaceList[0].mappedAddr.eglImage != nullptr) {
        NvBufSurfaceUnMapEglImage(s->surface, 0);
      }
      NvBufSurfaceDestroy(s->surface);
      s->surface = nullptr;
    }
    if (s->dmabuf_fd >= 0) {
      ::close(s->dmabuf_fd);
      s->dmabuf_fd = -1;
    }
  }

  void DestroyAllSlots() {
    for (auto& kv : slots) {
      DestroySlot(&kv.second);
    }
    slots.clear();
  }

  bool ImportSlot(const RegisterSlotMsg& msg, int fd) {
    if (fd < 0) {
      return false;
    }
    auto existing = slots.find(msg.slot_id);
    if (existing != slots.end()) {
      DestroySlot(&existing->second);
      slots.erase(existing);
    }

    ImportedSlot slot;
    slot.dmabuf_fd = fd;
    slot.gpu_id = static_cast<int>(msg.map_params.gpuId);

    if (!EnsureCudaContext(slot.gpu_id)) {
      DestroySlot(&slot);
      return false;
    }
    NvBufSurfaceMapParams params = msg.map_params;
    params.fd = static_cast<uint64_t>(fd);
    if (NvBufSurfaceImport(&slot.surface, &params) != 0 ||
        slot.surface == nullptr) {
      DestroySlot(&slot);
      return false;
    }
    if (NvBufSurfaceMapEglImage(slot.surface, 0) != 0 ||
        slot.surface->surfaceList[0].mappedAddr.eglImage == nullptr) {
      DestroySlot(&slot);
      return false;
    }
    if (cuGraphicsEGLRegisterImage(
            &slot.egl_resource, slot.surface->surfaceList[0].mappedAddr.eglImage,
            CU_GRAPHICS_MAP_RESOURCE_FLAGS_READ_ONLY) != CUDA_SUCCESS) {
      DestroySlot(&slot);
      return false;
    }
    if (cuGraphicsResourceGetMappedEglFrame(&slot.egl_frame, slot.egl_resource,
                                            0, 0) != CUDA_SUCCESS) {
      DestroySlot(&slot);
      return false;
    }
    if (slot.egl_frame.frameType == CU_EGL_FRAME_TYPE_ARRAY) {
      cudaResourceDesc res_desc{};
      res_desc.resType = cudaResourceTypeArray;
      res_desc.res.array.array =
          reinterpret_cast<cudaArray_t>(slot.egl_frame.frame.pArray[0]);
      cudaTextureDesc tex_desc{};
      tex_desc.addressMode[0] = cudaAddressModeClamp;
      tex_desc.addressMode[1] = cudaAddressModeClamp;
      tex_desc.filterMode = cudaFilterModePoint;
      tex_desc.readMode = cudaReadModeElementType;
      tex_desc.normalizedCoords = 0;
      if (cudaCreateTextureObject(&slot.y_tex, &res_desc, &tex_desc, nullptr) !=
          cudaSuccess) {
        DestroySlot(&slot);
        return false;
      }
    }
    slots.emplace(msg.slot_id, slot);
    slot_imports.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  void RxLoop() {
    uint8_t buf[1024];
    while (!stop_requested.load()) {
      pollfd pfd{};
      pfd.fd = sock_fd;
      pfd.events = POLLIN;
      const int pr = ::poll(&pfd, 1, 100);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) {
        continue;
      }
      if (!(pfd.revents & POLLIN)) {
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
          break;
        }
        continue;
      }
      int recv_fd = -1;
      bool truncated = false;
      const ssize_t n =
          RecvWithOptionalFd(sock_fd, buf, sizeof(buf), &recv_fd, 0, &truncated);
      if (n <= 0 || truncated) {
        if (recv_fd >= 0) ::close(recv_fd);
        break;
      }
      uint32_t type = 0;
      if (static_cast<size_t>(n) >= sizeof(type)) {
        std::memcpy(&type, buf, sizeof(type));
      }
      if (type == static_cast<uint32_t>(MsgType::kRegisterSlot) &&
          static_cast<size_t>(n) == sizeof(RegisterSlotMsg)) {
        RegisterSlotMsg reg{};
        std::memcpy(&reg, buf, sizeof(reg));
        if (!ImportSlot(reg, recv_fd)) {
          break;
        }
      } else if (type == static_cast<uint32_t>(MsgType::kFrameNotify) &&
                 static_cast<size_t>(n) == sizeof(FrameNotifyMsg)) {
        if (recv_fd >= 0) ::close(recv_fd);
        FrameNotifyMsg notify{};
        std::memcpy(&notify, buf, sizeof(notify));
        auto it = slots.find(notify.slot_id);
        if (it != slots.end()) {
          const auto& s = it->second;
          OrinDmabufFrameView view{};
          view.slot_id = notify.slot_id;
          view.width = notify.width;
          view.height = notify.height;
          view.color_format = notify.color_format;
          view.layout = notify.layout;
          view.seq_num = notify.seq_num;
          view.pts_ns = notify.pts_ns;
          view.capture_realtime_ns = notify.capture_realtime_ns;
          view.capture_monotonic_ns = notify.capture_monotonic_ns;
          view.y_texture = static_cast<uint64_t>(s.y_tex);
          view.is_block_linear =
              (s.egl_frame.frameType == CU_EGL_FRAME_TYPE_ARRAY);
          if (view.is_block_linear) {
            view.y_array = (s.egl_frame.planeCount > 0)
                               ? s.egl_frame.frame.pArray[0]
                               : nullptr;
            view.uv_array = (s.egl_frame.planeCount > 1)
                                ? s.egl_frame.frame.pArray[1]
                                : nullptr;
          } else {
            view.y_pitch_ptr = (s.egl_frame.planeCount > 0)
                                   ? s.egl_frame.frame.pPitch[0]
                                   : nullptr;
            view.pitch = s.egl_frame.pitch;
          }
          if (callback) {
            callback(view);
          }
          frames_received.fetch_add(1, std::memory_order_relaxed);
        } else {
          missing_slot_drops.fetch_add(1, std::memory_order_relaxed);
        }
        FrameAckMsg ack{};
        ack.slot_id = notify.slot_id;
        ack.seq_num = notify.seq_num;
        const ssize_t ack_sent =
            ::send(sock_fd, &ack, sizeof(ack), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (ack_sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
          break;
        }
      } else {
        if (recv_fd >= 0) ::close(recv_fd);
      }
    }
    DestroyAllSlots();
    if (sock_fd >= 0) {
      ::close(sock_fd);
      sock_fd = -1;
    }
    connected.store(false);
  }

  std::string socket_path;
  FrameCallback callback;
  int sock_fd = -1;
  std::atomic<bool> stop_requested{false};
  std::atomic<bool> connected{false};
  std::atomic<uint64_t> frames_received{0};
  std::atomic<uint64_t> slot_imports{0};
  std::atomic<uint64_t> missing_slot_drops{0};
  std::unordered_map<uint32_t, ImportedSlot> slots;
  std::thread rx_thread;
};

OrinDmabufSubscriber::OrinDmabufSubscriber(std::string socket_path,
                                           FrameCallback callback)
    : impl_(std::make_unique<Impl>(std::move(socket_path),
                                   std::move(callback))) {}

OrinDmabufSubscriber::~OrinDmabufSubscriber() { Stop(); }

bool OrinDmabufSubscriber::Connect(uint32_t timeout_ms) {
  Stop();
  sockaddr_un addr{};
  if (!MakeUnixAddress(impl_->socket_path, &addr)) {
    return false;
  }
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    const int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) {
      return false;
    }
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
      impl_->sock_fd = fd;
      impl_->stop_requested.store(false);
      impl_->connected.store(true);
      impl_->rx_thread = std::thread(&Impl::RxLoop, impl_.get());
      return true;
    }
    ::close(fd);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return false;
}

void OrinDmabufSubscriber::Stop() {
  impl_->stop_requested.store(true);
  if (impl_->rx_thread.joinable()) {
    impl_->rx_thread.join();
  }
  if (impl_->sock_fd >= 0) {
    ::close(impl_->sock_fd);
    impl_->sock_fd = -1;
  }
  impl_->connected.store(false);
}

bool OrinDmabufSubscriber::is_connected() const {
  return impl_->connected.load();
}

uint64_t OrinDmabufSubscriber::frames_received() const {
  return impl_->frames_received.load();
}

uint64_t OrinDmabufSubscriber::slot_imports() const {
  return impl_->slot_imports.load();
}

uint64_t OrinDmabufSubscriber::missing_slot_drops() const {
  return impl_->missing_slot_drops.load();
}

#else  // !CYBER_USE_ORIN_DMABUF

struct OrinDmabufPublisher::Impl {};
struct OrinDmabufSubscriber::Impl {};

OrinDmabufPublisher::OrinDmabufPublisher(std::string, size_t) {}
OrinDmabufPublisher::~OrinDmabufPublisher() = default;
bool OrinDmabufPublisher::Start() { return false; }
void OrinDmabufPublisher::Stop() {}
void OrinDmabufPublisher::ResetSlots() {}
void OrinDmabufPublisher::DrainAcks() {}
bool OrinDmabufPublisher::Publish(const NvBufSurface*, std::shared_ptr<void>,
                                  uint64_t, uint64_t, uint64_t) {
  return false;
}
OrinDmabufPublisherStats OrinDmabufPublisher::stats() const { return {}; }

OrinDmabufSubscriber::OrinDmabufSubscriber(std::string, FrameCallback) {}
OrinDmabufSubscriber::~OrinDmabufSubscriber() = default;
bool OrinDmabufSubscriber::Connect(uint32_t) { return false; }
void OrinDmabufSubscriber::Stop() {}
bool OrinDmabufSubscriber::is_connected() const { return false; }
uint64_t OrinDmabufSubscriber::frames_received() const { return 0; }
uint64_t OrinDmabufSubscriber::slot_imports() const { return 0; }
uint64_t OrinDmabufSubscriber::missing_slot_drops() const { return 0; }

#endif  // CYBER_USE_ORIN_DMABUF

}  // namespace transport
}  // namespace cyber
}  // namespace apollo
