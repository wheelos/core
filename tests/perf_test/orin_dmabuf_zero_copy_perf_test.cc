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
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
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
constexpr size_t kWarmupFrames = 30;
constexpr size_t kMeasureFrames = 300;
constexpr size_t kTotalFrames = kWarmupFrames + kMeasureFrames;

uint64_t NowNs(clockid_t clock_id) {
  timespec ts{};
  clock_gettime(clock_id, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
         static_cast<uint64_t>(ts.tv_nsec);
}

double Percentile(std::vector<double> values, double q) {
  if (values.empty()) return 0.0;
  std::sort(values.begin(), values.end());
  const size_t idx = std::min(
      values.size() - 1,
      static_cast<size_t>(q * static_cast<double>(values.size() - 1)));
  return values[idx];
}

void RunPerfCase(const char* label, bool touch_gpu) {
  const std::string sock_path = "/tmp/cyber_orin_dmabuf_perf_" +
                                std::string(label) + "_" +
                                std::to_string(getpid()) + ".sock";
  OrinDmabufPublisher publisher(sock_path, /*max_in_flight=*/2);
  ASSERT_TRUE(publisher.Start());

  const pid_t pid = fork();
  ASSERT_GE(pid, 0);
  if (pid == 0) {
    if (cudaFree(nullptr) != cudaSuccess) _exit(20);
    cudaStream_t stream = nullptr;
    if (cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking) !=
        cudaSuccess) {
      _exit(21);
    }
    uint8_t* dev_row = nullptr;
    uint8_t* host_row = nullptr;
    if (touch_gpu) {
      if (cudaMalloc(&dev_row, kWidth) != cudaSuccess ||
          cudaHostAlloc(&host_row, kWidth, cudaHostAllocDefault) !=
              cudaSuccess) {
        if (dev_row != nullptr) cudaFree(dev_row);
        if (host_row != nullptr) cudaFreeHost(host_row);
        cudaStreamDestroy(stream);
        _exit(22);
      }
    }

    std::mutex mu;
    std::vector<double> lat_us;
    lat_us.reserve(kMeasureFrames);
    uint64_t received = 0;
    uint64_t gpu_errors = 0;
    uint64_t t_first = 0;
    uint64_t t_last = 0;

    OrinDmabufSubscriber sub(sock_path, [&](const OrinDmabufFrameView& v) {
      if (touch_gpu) {
        if (!v.is_block_linear || v.y_array == nullptr) {
          std::lock_guard<std::mutex> lock(mu);
          ++gpu_errors;
          return;
        }
        CUDA_MEMCPY2D c{};
        c.srcMemoryType = CU_MEMORYTYPE_ARRAY;
        c.srcArray = static_cast<CUarray>(v.y_array);
        c.dstMemoryType = CU_MEMORYTYPE_DEVICE;
        c.dstDevice = reinterpret_cast<CUdeviceptr>(dev_row);
        c.dstPitch = kWidth;
        c.WidthInBytes = kWidth;
        c.Height = 1;
        if (cuMemcpy2DAsync(&c, static_cast<CUstream>(stream)) !=
                CUDA_SUCCESS ||
            cudaMemcpyAsync(host_row, dev_row, 16, cudaMemcpyDeviceToHost,
                            stream) != cudaSuccess ||
            cudaStreamSynchronize(stream) != cudaSuccess) {
          std::lock_guard<std::mutex> lock(mu);
          ++gpu_errors;
          return;
        }
      }
      const uint64_t now = NowNs(CLOCK_MONOTONIC);
      std::lock_guard<std::mutex> lock(mu);
      if (received >= kWarmupFrames) {
        if (t_first == 0) t_first = now;
        t_last = now;
        if (now >= v.capture_monotonic_ns) {
          lat_us.push_back(static_cast<double>(now - v.capture_monotonic_ns) /
                           1000.0);
        }
      }
      ++received;
    });

    if (!sub.Connect(5000)) {
      _exit(10);
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < deadline) {
      {
        std::lock_guard<std::mutex> lock(mu);
        if (received >= kTotalFrames || gpu_errors > 0) break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const uint64_t imports = sub.slot_imports();
    sub.Stop();
    if (dev_row != nullptr) cudaFree(dev_row);
    if (host_row != nullptr) cudaFreeHost(host_row);
    cudaStreamDestroy(stream);

    if (gpu_errors > 0) _exit(23);
    if (received < kTotalFrames) _exit(11);
    if (imports != kSlotCount) _exit(12);

    double avg_us = 0.0;
    for (double x : lat_us) avg_us += x;
    avg_us /= static_cast<double>(lat_us.size());
    const double p50 = Percentile(lat_us, 0.50);
    const double p95 = Percentile(lat_us, 0.95);
    const double p99 = Percentile(lat_us, 0.99);
    const double mx = Percentile(lat_us, 1.0);
    const double span_s =
        t_last > t_first ? static_cast<double>(t_last - t_first) / 1e9 : 0.0;
    const double rate_fps = span_s > 0.0 ? (kMeasureFrames - 1) / span_s : 0.0;

    std::cout << "[ORIN_DMABUF_PERF_" << label << "] frames=" << kMeasureFrames
              << " imports=" << imports << " avg_us=" << avg_us
              << " p50_us=" << p50 << " p95_us=" << p95 << " p99_us=" << p99
              << " max_us=" << mx << " fps=" << rate_fps << std::endl;

    if (p95 >= 5000.0) _exit(13);
    _exit(0);
  }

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
  }

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  size_t sent = 0;
  while (sent < kTotalFrames && std::chrono::steady_clock::now() < deadline) {
    NvBufSurface* surf = surfaces[sent % kSlotCount];
    auto keep = std::make_shared<int>(static_cast<int>(sent));
    const uint64_t rt = NowNs(CLOCK_REALTIME);
    const uint64_t mono = NowNs(CLOCK_MONOTONIC);
    if (publisher.Publish(surf, keep, static_cast<uint64_t>(sent) * 1000, rt,
                          mono)) {
      ++sent;
    } else {
      std::this_thread::yield();
    }
  }
  EXPECT_EQ(sent, kTotalFrames);

  int status = 0;
  ASSERT_EQ(waitpid(pid, &status, 0), pid);
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 0);
  EXPECT_EQ(publisher.stats().register_events, kSlotCount);

  publisher.Stop();
  for (auto* s : surfaces) {
    if (s != nullptr) NvBufSurfaceDestroy(s);
  }
}

TEST(OrinDmabufZeroCopyPerfTest, CrossProcessHeaderNotifyLatency) {
  RunPerfCase("IPC_HDR", /*touch_gpu=*/false);
}

TEST(OrinDmabufZeroCopyPerfTest, CrossProcessGpuReadAndSyncLatency) {
  RunPerfCase("GPU_READ", /*touch_gpu=*/true);
}

}  // namespace
}  // namespace transport
}  // namespace cyber
}  // namespace apollo

#else
#include <gtest/gtest.h>
TEST(OrinDmabufZeroCopyPerfTest, SkippedWithoutOrinDmabuf) {
  GTEST_SKIP() << "Requires --config=orin_dmabuf on Jetson Orin.";
}
#endif
