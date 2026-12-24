/******************************************************************************
 * Copyright 2018 The Apollo Authors. All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *****************************************************************************/

#include "cyber/croutine/croutine.h"

#include <algorithm>
#include <utility>

#include "cyber/base/concurrent_object_pool.h"
#include "cyber/common/global_data.h"
#include "cyber/common/log.h"
#include "cyber/croutine/detail/routine_context.h"

namespace apollo {
namespace cyber {
namespace croutine {

thread_local CRoutine *CRoutine::current_routine_ = nullptr;
thread_local char *CRoutine::main_stack_ = nullptr;

#if defined(__GNUC__) || defined(__clang__)
#define CYBER_CROUTINE_NOINLINE __attribute__((noinline))
#define CYBER_CROUTINE_COMPILER_BARRIER() asm volatile("" ::: "memory")
#else
#define CYBER_CROUTINE_NOINLINE
#define CYBER_CROUTINE_COMPILER_BARRIER()
#endif

// Keep TLS accessors and Yield out-of-line so -O3/LTO cannot hoist thread
// pointers (e.g., tpidr_el0 on aarch64) across cross-thread coroutine yields.
CYBER_CROUTINE_NOINLINE CRoutine *CRoutine::GetCurrentRoutine() {
  CYBER_CROUTINE_COMPILER_BARRIER();
  return current_routine_;
}

CYBER_CROUTINE_NOINLINE char **CRoutine::GetMainStack() {
  CYBER_CROUTINE_COMPILER_BARRIER();
  return &main_stack_;
}

CYBER_CROUTINE_NOINLINE void CRoutine::Yield(const RoutineState &state) {
  auto *routine = GetCurrentRoutine();
  routine->set_state(state);
  SwapContext(routine->GetStack(), GetMainStack());
}

CYBER_CROUTINE_NOINLINE void CRoutine::Yield() {
  SwapContext(GetCurrentRoutine()->GetStack(), GetMainStack());
}

namespace {
std::shared_ptr<base::CCObjectPool<RoutineContext>> context_pool = nullptr;
std::once_flag pool_init_flag;

void CRoutineEntry(void *arg) {
  CRoutine *r = static_cast<CRoutine *>(arg);
  r->Run();
  CRoutine::Yield(RoutineState::FINISHED);
}
}  // namespace

CRoutine::CRoutine(const std::function<void()> &func) : func_(func) {
  std::call_once(pool_init_flag, [&]() {
    uint32_t routine_num = common::GlobalData::Instance()->ComponentNums();
    auto &global_conf = common::GlobalData::Instance()->Config();
    if (global_conf.has_scheduler_conf() &&
        global_conf.scheduler_conf().has_routine_num()) {
      routine_num =
          std::max(routine_num, global_conf.scheduler_conf().routine_num());
    }
    context_pool.reset(new base::CCObjectPool<RoutineContext>(routine_num));
  });

  context_ = context_pool->GetObject();
  if (context_ == nullptr) {
    AWARN << "Maximum routine context number exceeded! Please check "
             "[routine_num] in config file.";
    context_.reset(new RoutineContext());
  }

  MakeContext(CRoutineEntry, this, context_.get());
  state_.store(RoutineState::READY, std::memory_order_release);
  updated_.test_and_set(std::memory_order_release);
}

CRoutine::~CRoutine() { context_ = nullptr; }

RoutineState CRoutine::Resume() {
  if (cyber_unlikely(force_stop_.load(std::memory_order_acquire))) {
    state_.store(RoutineState::FINISHED, std::memory_order_release);
    return RoutineState::FINISHED;
  }

  const RoutineState current = state_.load(std::memory_order_acquire);
  if (cyber_unlikely(current != RoutineState::READY)) {
    AERROR << "Invalid Routine State!";
    return current;
  }

  RecordSchedulingResume();
  current_routine_ = this;
  SwapContext(GetMainStack(), GetStack());
  current_routine_ = nullptr;
  return state_.load(std::memory_order_acquire);
}

void CRoutine::Stop() { force_stop_.store(true, std::memory_order_release); }

void CRoutine::set_scheduling_metric(
    std::shared_ptr<metrics::Endpoint> metric) {
  scheduling_metric_ = std::move(metric);
}

void CRoutine::MarkSchedulingReady() {
  if (!scheduling_metric_ ||
      metrics::Registry::Instance().mode() == metrics::Mode::Off) {
    return;
  }
  const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                       metrics::Clock::now().time_since_epoch())
                       .count();
  uint64_t empty = 0;
  scheduling_ready_ns_.compare_exchange_strong(
      empty, static_cast<uint64_t>(now), std::memory_order_relaxed);
}

void CRoutine::RecordSchedulingResume() {
  if (!scheduling_metric_) return;
  const auto ready =
      scheduling_ready_ns_.exchange(0, std::memory_order_relaxed);
  if (ready == 0) return;
  const auto now = metrics::Clock::now();
  const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           now.time_since_epoch())
                           .count() -
                       static_cast<int64_t>(ready);
  if (elapsed >= 0) {
    scheduling_metric_->ObserveSchedulingLatency(
        std::chrono::nanoseconds(elapsed), now);
  }
}

}  // namespace croutine
}  // namespace cyber
}  // namespace apollo
