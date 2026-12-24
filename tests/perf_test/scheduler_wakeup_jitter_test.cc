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

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/common/global_data.h"
#include "cyber/croutine/croutine.h"
#include "cyber/init.h"
#include "cyber/scheduler/scheduler_factory.h"

namespace apollo {
namespace cyber {
namespace {

using Clock = std::chrono::steady_clock;

int64_t PercentileNs(std::vector<int64_t>* samples, double percentile) {
  std::sort(samples->begin(), samples->end());
  const std::size_t idx = static_cast<std::size_t>(
      percentile * static_cast<double>(samples->size() - 1));
  return (*samples)[idx];
}

TEST(SchedulerWakeupJitterTest, CoroutineWakeupCompletesWithBoundedJitter) {
  constexpr int kWarmup = 32;
  constexpr int kSamples = 500;
  constexpr int kTotal = kWarmup + kSamples;

  auto* sched = scheduler::Instance();
  ASSERT_NE(sched, nullptr);

  const std::string task_name = "perf_wakeup_jitter_task";
  const uint64_t task_id = common::GlobalData::RegisterTaskName(task_name);

  std::mutex mu;
  std::condition_variable cv;
  std::atomic<int> requested{0};
  std::atomic<int> completed{0};
  std::atomic<int> null_tls_count{0};
  std::atomic<bool> stop{false};
  std::atomic<bool> parked{false};
  std::atomic<int64_t> notify_ns{0};

  std::vector<int64_t> latencies_ns;
  latencies_ns.reserve(kSamples);

  struct TaskCleanupGuard {
    scheduler::Scheduler* sched = nullptr;
    std::string task_name;
    std::atomic<bool>* stop = nullptr;
    bool active = false;

    void Cleanup() {
      if (!active) {
        return;
      }
      active = false;
      stop->store(true, std::memory_order_release);
      EXPECT_TRUE(sched->RemoveTask(task_name));
    }

    ~TaskCleanupGuard() { Cleanup(); }
  } cleanup{sched, task_name, &stop, false};

  ASSERT_TRUE(sched->CreateTask(
      [&]() {
        while (!stop.load(std::memory_order_acquire)) {
          auto* routine = croutine::CRoutine::GetCurrentRoutine();
          if (routine == nullptr) {
            null_tls_count.fetch_add(1, std::memory_order_relaxed);
            break;
          }
          parked.store(false, std::memory_order_relaxed);
          const int seen = completed.load(std::memory_order_relaxed);
          if (seen < requested.load(std::memory_order_acquire)) {
            const int64_t now_ns =
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    Clock::now().time_since_epoch())
                    .count();
            const int64_t delta_ns =
                now_ns - notify_ns.load(std::memory_order_acquire);
            if (seen >= kWarmup) {
              latencies_ns.push_back(std::max<int64_t>(0, delta_ns));
            }
            {
              std::lock_guard<std::mutex> lock(mu);
              completed.store(seen + 1, std::memory_order_release);
            }
            cv.notify_one();
          }

          routine->set_state(croutine::RoutineState::DATA_WAIT);
          // Enforce store-load ordering between DATA_WAIT and requested so
          // NotifyProcessor either sees DATA_WAIT or we observe the request.
          std::atomic_thread_fence(std::memory_order_seq_cst);
          if (completed.load(std::memory_order_relaxed) <
                  requested.load(std::memory_order_acquire) ||
              stop.load(std::memory_order_acquire)) {
            routine->set_state(croutine::RoutineState::READY);
            continue;
          }
          parked.store(true, std::memory_order_release);
          croutine::CRoutine::Yield();
        }
      },
      task_name));
  cleanup.active = true;

  for (int i = 0; i < kTotal; ++i) {
    const auto park_deadline = Clock::now() + std::chrono::seconds(2);
    while (!parked.load(std::memory_order_acquire) &&
           Clock::now() < park_deadline) {
      std::this_thread::yield();
    }
    ASSERT_TRUE(parked.load(std::memory_order_acquire))
        << "Coroutine did not park in DATA_WAIT before iteration " << i;

    notify_ns.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        Clock::now().time_since_epoch())
                        .count(),
                    std::memory_order_release);
    requested.store(i + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ASSERT_TRUE(sched->NotifyTask(task_id));

    std::unique_lock<std::mutex> lock(mu);
    ASSERT_TRUE(cv.wait_for(
        lock, std::chrono::seconds(2),
        [&]() { return completed.load(std::memory_order_acquire) >= i + 1; }))
        << "Timed out waiting for wakeup " << i;
  }

  cleanup.Cleanup();

  EXPECT_EQ(null_tls_count.load(), 0);
  EXPECT_EQ(completed.load(), kTotal);
  ASSERT_EQ(latencies_ns.size(), static_cast<std::size_t>(kSamples));

  const int64_t p50 = PercentileNs(&latencies_ns, 0.50);
  const int64_t p95 = PercentileNs(&latencies_ns, 0.95);
  const int64_t p99 = PercentileNs(&latencies_ns, 0.99);
  const int64_t max_ns = latencies_ns.back();
  std::cout << "{\"metric\":\"scheduler_wakeup_jitter\",\"samples\":"
            << kSamples << ",\"p50_ns\":" << p50 << ",\"p95_ns\":" << p95
            << ",\"p99_ns\":" << p99 << ",\"max_ns\":" << max_ns << "}"
            << std::endl;

  // Low-bar CI guard against stalls/deadlocks while recording exact quantiles.
  EXPECT_LT(p99, 50LL * 1000LL * 1000LL);
}

}  // namespace
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int ret = RUN_ALL_TESTS();
  apollo::cyber::Clear();
  return ret;
}
