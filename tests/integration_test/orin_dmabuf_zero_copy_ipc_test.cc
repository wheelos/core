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

#if defined(CYBER_USE_ORIN_DMABUF)
#include <dirent.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <cuda.h>
#include <cuda_runtime.h>
#include <gtest/gtest.h>
#include <nvbufsurface.h>

namespace apollo {
namespace cyber {
namespace transport {
namespace {

constexpr uint32_t kWidth = 1920;
constexpr uint32_t kHeight = 1080;
constexpr size_t kSlotCount = 4;
constexpr size_t kNumFrames = 24;

size_t CountOpenFds() {
  DIR* dir = opendir("/proc/self/fd");
  if (!dir) return 0;
  size_t c = 0;
  while (readdir(dir)) ++c;
  closedir(dir);
  return c >= 2 ? c - 2 : 0;
}

uint64_t NowNs(clockid_t clock_id) {
  timespec ts{};
  clock_gettime(clock_id, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
         static_cast<uint64_t>(ts.tv_nsec);
}

TEST(OrinDmabufZeroCopyIpcTest, TransfersNv12BlockLinearWithZeroCopyAndIntegrity) {
  const std::string sock_path =
      "/tmp/cyber_orin_dmabuf_ipc_test_" + std::to_string(getpid()) + ".sock";
  const size_t fds_before = CountOpenFds();
  OrinDmabufPublisher publisher(sock_path, /*max_in_flight=*/2);
  ASSERT_TRUE(publisher.Start());

  // Fork BEFORE initializing CUDA in the parent so the child creates its own
  // independent CUDA context (valid Orin cross-process test).
  const pid_t pid = fork();
  ASSERT_GE(pid, 0);
  if (pid == 0) {
    cudaFree(nullptr);
    std::mutex mu;
    uint64_t verified = 0;
    uint64_t mismatches = 0;
    uint64_t meta_errors = 0;
    uint64_t order_errors = 0;
    uint64_t expected_seq = 0;

    OrinDmabufSubscriber sub(sock_path, [&](const OrinDmabufFrameView& v) {
      if (!v.is_block_linear || v.y_array == nullptr || v.uv_array == nullptr ||
          v.width != kWidth || v.height != kHeight ||
          v.pts_ns != (v.seq_num + 1) * 33000000ULL) {
        std::lock_guard<std::mutex> lock(mu);
        ++meta_errors;
        return;
      }
      bool order_ok = true;
      {
        std::lock_guard<std::mutex> lock(mu);
        if (v.seq_num != expected_seq) {
          order_ok = false;
          ++order_errors;
        }
        expected_seq = v.seq_num + 1;
      }
      if (!order_ok) {
        return;
      }

      const uint8_t expected_y = static_cast<uint8_t>(0x20 + (v.slot_id * 17));
      const uint8_t expected_uv = static_cast<uint8_t>(0x60 + (v.slot_id * 13));
      uint8_t row_buf[16] = {};
      bool ok = true;
      for (size_t row : {size_t{0}, size_t{7}, size_t{15}}) {
        CUDA_MEMCPY2D c{};
        c.srcMemoryType = CU_MEMORYTYPE_ARRAY;
        c.srcArray = static_cast<CUarray>(v.y_array);
        c.srcY = row;
        c.dstMemoryType = CU_MEMORYTYPE_HOST;
        c.dstHost = row_buf;
        c.dstPitch = sizeof(row_buf);
        c.WidthInBytes = sizeof(row_buf);
        c.Height = 1;
        if (cuMemcpy2D(&c) != CUDA_SUCCESS) {
          ok = false;
          break;
        }
        for (uint8_t b : row_buf) {
          if (b != expected_y) ok = false;
        }
      }
      if (ok) {
        CUDA_MEMCPY2D uv{};
        uv.srcMemoryType = CU_MEMORYTYPE_ARRAY;
        uv.srcArray = static_cast<CUarray>(v.uv_array);
        uv.dstMemoryType = CU_MEMORYTYPE_HOST;
        uv.dstHost = row_buf;
        uv.dstPitch = sizeof(row_buf);
        uv.WidthInBytes = sizeof(row_buf);
        uv.Height = 1;
        if (cuMemcpy2D(&uv) != CUDA_SUCCESS) {
          ok = false;
        } else {
          for (uint8_t b : row_buf) {
            if (b != expected_uv) ok = false;
          }
        }
      }
      std::lock_guard<std::mutex> lock(mu);
      if (ok) {
        ++verified;
      } else {
        ++mismatches;
      }
    });

    if (!sub.Connect(5000)) {
      _exit(10);
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
      {
        std::lock_guard<std::mutex> lock(mu);
        if (verified >= kNumFrames) break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const uint64_t imports = sub.slot_imports();
    const uint64_t missing = sub.missing_slot_drops();
    sub.Stop();
    if (verified != kNumFrames) _exit(11);
    if (mismatches != 0) _exit(12);
    if (meta_errors != 0) _exit(13);
    if (imports != kSlotCount) _exit(14);
    if (order_errors != 0) _exit(15);
    if (missing != 0) _exit(16);
    _exit(0);
  }

  // Producer allocates 4 real NVMM NV12 Block-Linear surfaces (Y + UV planes).
  std::vector<NvBufSurface*> surfaces(kSlotCount, nullptr);
  for (size_t i = 0; i < kSlotCount; ++i) {
    NvBufSurfaceCreateParams p{};
    p.gpuId = 0;
    p.width = kWidth;
    p.height = kHeight;
    p.colorFormat = NVBUF_COLOR_FORMAT_NV12;
    p.layout = NVBUF_LAYOUT_BLOCK_LINEAR;
    p.memType = NVBUF_MEM_SURFACE_ARRAY;
    ASSERT_EQ(NvBufSurfaceCreate(&surfaces[i], 1, &p), 0);
    surfaces[i]->numFilled = 1;

    ASSERT_EQ(NvBufSurfaceMap(surfaces[i], 0, 0, NVBUF_MAP_WRITE), 0);
    uint8_t* y_base =
        static_cast<uint8_t*>(surfaces[i]->surfaceList[0].mappedAddr.addr[0]);
    const uint32_t y_pitch = surfaces[i]->surfaceList[0].planeParams.pitch[0];
    const uint8_t y_pattern = static_cast<uint8_t>(0x20 + (i * 17));
    for (uint32_t row = 0; row < 16; ++row) {
      std::memset(y_base + static_cast<size_t>(row) * y_pitch, y_pattern, kWidth);
    }
    ASSERT_EQ(NvBufSurfaceSyncForDevice(surfaces[i], 0, 0), 0);
    ASSERT_EQ(NvBufSurfaceUnMap(surfaces[i], 0, 0), 0);

    ASSERT_EQ(NvBufSurfaceMap(surfaces[i], 0, 1, NVBUF_MAP_WRITE), 0);
    uint8_t* uv_base =
        static_cast<uint8_t*>(surfaces[i]->surfaceList[0].mappedAddr.addr[1]);
    const uint32_t uv_pitch = surfaces[i]->surfaceList[0].planeParams.pitch[1];
    const uint8_t uv_pattern = static_cast<uint8_t>(0x60 + (i * 13));
    for (uint32_t row = 0; row < 8; ++row) {
      std::memset(uv_base + static_cast<size_t>(row) * uv_pitch, uv_pattern,
                  kWidth);
    }
    ASSERT_EQ(NvBufSurfaceSyncForDevice(surfaces[i], 0, 1), 0);
    ASSERT_EQ(NvBufSurfaceUnMap(surfaces[i], 0, 1), 0);
  }

  // Wait for child to connect and send all frames, tracking keep_alive release.
  std::vector<std::weak_ptr<int>> weak_tokens;
  weak_tokens.reserve(kNumFrames);
  const auto conn_deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  size_t sent = 0;
  while (sent < kNumFrames && std::chrono::steady_clock::now() < conn_deadline) {
    NvBufSurface* surf = surfaces[sent % kSlotCount];
    auto keep = std::make_shared<int>(static_cast<int>(sent));
    const uint64_t pts = static_cast<uint64_t>(sent + 1) * 33000000ULL;
    if (publisher.Publish(surf, keep, pts, NowNs(CLOCK_REALTIME),
                          NowNs(CLOCK_MONOTONIC))) {
      weak_tokens.push_back(keep);
      ++sent;
    } else {
      std::this_thread::yield();
    }
  }
  EXPECT_EQ(sent, kNumFrames);

  int status = 0;
  ASSERT_EQ(waitpid(pid, &status, 0), pid);
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 0);

  publisher.DrainAcks();
  const auto st = publisher.stats();
  EXPECT_EQ(st.sent_frames, kNumFrames);
  EXPECT_EQ(st.acks_received, kNumFrames);
  EXPECT_EQ(st.active_in_flight, 0U);
  EXPECT_EQ(st.register_events, kSlotCount);
  EXPECT_EQ(st.send_errors, 0U);

  for (const auto& w : weak_tokens) {
    EXPECT_TRUE(w.expired());
  }

  publisher.Stop();
  for (auto* s : surfaces) {
    if (s != nullptr) NvBufSurfaceDestroy(s);
  }
  const size_t fds_after = CountOpenFds();
  EXPECT_EQ(fds_after, fds_before);
}

TEST(OrinDmabufZeroCopyIpcTest,
     EvictsOldestSlotIdWithoutAliasingBeyondMaxSlots) {
  constexpr size_t kTotalSurfaces = 36;  // > kMaxRegisteredSlots (32)
  constexpr size_t kCheckWidth = 64;
  constexpr size_t kCheckHeight = 64;
  const std::string sock_path =
      "/tmp/cyber_orin_dmabuf_evict_test_" + std::to_string(getpid()) + ".sock";
  const size_t fds_before = CountOpenFds();
  OrinDmabufPublisher publisher(sock_path, /*max_in_flight=*/2);
  ASSERT_TRUE(publisher.Start());

  const pid_t pid = fork();
  ASSERT_GE(pid, 0);
  constexpr size_t kExpectedFrames = kTotalSurfaces + 5;
  if (pid == 0) {
    cudaFree(nullptr);
    std::mutex mu;
    std::vector<uint8_t> observed_first_byte;
    observed_first_byte.reserve(kExpectedFrames);
    uint64_t mismatches = 0;

    OrinDmabufSubscriber sub(sock_path, [&](const OrinDmabufFrameView& v) {
      uint8_t px = 0;
      CUDA_MEMCPY2D c{};
      c.srcMemoryType = CU_MEMORYTYPE_ARRAY;
      c.srcArray = static_cast<CUarray>(v.y_array);
      c.dstMemoryType = CU_MEMORYTYPE_HOST;
      c.dstHost = &px;
      c.dstPitch = 1;
      c.WidthInBytes = 1;
      c.Height = 1;
      if (cuMemcpy2D(&c) != CUDA_SUCCESS) {
        std::lock_guard<std::mutex> lock(mu);
        ++mismatches;
        return;
      }
      // pts_ns encodes the exact expected byte value sent by the producer.
      const uint8_t expected = static_cast<uint8_t>(v.pts_ns & 0xFF);
      std::lock_guard<std::mutex> lock(mu);
      if (px != expected) {
        ++mismatches;
      }
      observed_first_byte.push_back(px);
    });

    if (!sub.Connect(5000)) _exit(10);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
      {
        std::lock_guard<std::mutex> lock(mu);
        if (observed_first_byte.size() >= kExpectedFrames) break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const size_t got = observed_first_byte.size();
    sub.Stop();
    if (got != kExpectedFrames) _exit(11);
    if (mismatches != 0) _exit(12);
    _exit(0);
  }

  std::vector<NvBufSurface*> surfaces(kTotalSurfaces, nullptr);
  for (size_t i = 0; i < kTotalSurfaces; ++i) {
    NvBufSurfaceCreateParams p{};
    p.gpuId = 0;
    p.width = kCheckWidth;
    p.height = kCheckHeight;
    p.colorFormat = NVBUF_COLOR_FORMAT_NV12;
    p.layout = NVBUF_LAYOUT_BLOCK_LINEAR;
    p.memType = NVBUF_MEM_SURFACE_ARRAY;
    ASSERT_EQ(NvBufSurfaceCreate(&surfaces[i], 1, &p), 0);
    surfaces[i]->numFilled = 1;
    ASSERT_EQ(NvBufSurfaceMap(surfaces[i], 0, 0, NVBUF_MAP_WRITE), 0);
    uint8_t* y_base =
        static_cast<uint8_t*>(surfaces[i]->surfaceList[0].mappedAddr.addr[0]);
    const uint32_t pitch = surfaces[i]->surfaceList[0].planeParams.pitch[0];
    const uint8_t val = static_cast<uint8_t>(10 + i);
    for (uint32_t r = 0; r < 4; ++r) {
      std::memset(y_base + static_cast<size_t>(r) * pitch, val, kCheckWidth);
    }
    ASSERT_EQ(NvBufSurfaceSyncForDevice(surfaces[i], 0, 0), 0);
    ASSERT_EQ(NvBufSurfaceUnMap(surfaces[i], 0, 0), 0);
  }

  auto send_one = [&](size_t idx) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    const uint8_t val = static_cast<uint8_t>(10 + idx);
    while (std::chrono::steady_clock::now() < deadline) {
      if (publisher.Publish(surfaces[idx], std::make_shared<int>(idx), val,
                            NowNs(CLOCK_REALTIME), NowNs(CLOCK_MONOTONIC))) {
        return true;
      }
      std::this_thread::yield();
    }
    return false;
  };

  for (size_t i = 0; i < 32; ++i) {
    ASSERT_TRUE(send_one(i));
  }
  // Touch surfaces 0..3 so surfaces 4..7 (not 0..3!) are LRU oldest.
  for (size_t i = 0; i < 4; ++i) {
    ASSERT_TRUE(send_one(i));
  }
  // Now sending 32..35 must evict 4..7 and reuse slot_ids 4..7.
  // Buggy next_slot_id % 32 would overwrite active slot_ids 0..3 instead!
  for (size_t i = 32; i < kTotalSurfaces; ++i) {
    ASSERT_TRUE(send_one(i));
  }
  // Re-sending active surface 0 must still read surface 0's pixel, not 32's!
  ASSERT_TRUE(send_one(0));

  int status = 0;
  ASSERT_EQ(waitpid(pid, &status, 0), pid);
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 0);

  publisher.DrainAcks();
  publisher.Stop();
  for (auto* s : surfaces) {
    if (s != nullptr) NvBufSurfaceDestroy(s);
  }
  EXPECT_EQ(CountOpenFds(), fds_before);
}

}  // namespace
}  // namespace transport
}  // namespace cyber
}  // namespace apollo

#else
#include <gtest/gtest.h>
TEST(OrinDmabufZeroCopyIpcTest, SkippedWithoutOrinDmabuf) {
  GTEST_SKIP() << "Requires --config=orin_dmabuf on Jetson Orin.";
}
#endif
