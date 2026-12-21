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

#include "cyber/tools/cyber_recorder/play/play_task_consumer.h"

#include "cyber/common/log.h"
#include "cyber/time/time.h"

namespace apollo {
namespace cyber {
namespace record {

const uint64_t PlayTaskConsumer::kPauseSleepNanoSec = 100000000UL;
const uint64_t PlayTaskConsumer::kWaitProduceSleepNanoSec = 5000000UL;
const uint64_t PlayTaskConsumer::MIN_SLEEP_DURATION_NS = 200000000UL;

PlayTaskConsumer::PlayTaskConsumer(const TaskBufferPtr& task_buffer,
                                   double play_rate)
    : play_rate_(play_rate),
      consume_th_(nullptr),
      task_buffer_(task_buffer),
      is_stopped_(true),
      is_paused_(false),
      is_playonce_(false),
      base_msg_play_time_ns_(0),
      base_msg_real_time_ns_(0),
      last_played_msg_real_time_ns_(0) {
  if (play_rate_ <= 0) {
    AERROR << "invalid play rate: " << play_rate_
           << " , we will use default value(1.0).";
    play_rate_ = 1.0;
  }
}

PlayTaskConsumer::~PlayTaskConsumer() { Stop(); }

void PlayTaskConsumer::Start(uint64_t begin_time_ns) {
  if (!is_stopped_.exchange(false)) {
    return;
  }
  begin_time_ns_ = begin_time_ns;
  consume_th_.reset(new std::thread(&PlayTaskConsumer::ThreadFunc, this));
}

void PlayTaskConsumer::Stop() {
  if (is_stopped_.exchange(true)) {
    return;
  }
  task_buffer_->Close();
  pause_cv_.notify_all();
  if (consume_th_ != nullptr && consume_th_->joinable()) {
    consume_th_->join();
    consume_th_ = nullptr;
  }
}

void PlayTaskConsumer::Pause() {
  {
    std::lock_guard<std::mutex> lock(pause_mutex_);
    is_paused_.store(true, std::memory_order_release);
  }
  pause_cv_.notify_all();
}

void PlayTaskConsumer::PlayOnce() {
  {
    std::lock_guard<std::mutex> lock(pause_mutex_);
    is_playonce_.store(true, std::memory_order_release);
  }
  pause_cv_.notify_all();
}

void PlayTaskConsumer::Continue() {
  {
    std::lock_guard<std::mutex> lock(pause_mutex_);
    is_paused_.store(false, std::memory_order_release);
  }
  pause_cv_.notify_all();
}

void PlayTaskConsumer::ThreadFunc() {
  using SteadyClock = std::chrono::steady_clock;
  SteadyClock::time_point base_steady_time;
  std::chrono::nanoseconds accumulated_pause_duration{0};

  while (!is_stopped_.load()) {
    if (is_paused_.load(std::memory_order_acquire) &&
        !is_playonce_.load(std::memory_order_acquire) && !is_stopped_.load()) {
      const auto pause_start = SteadyClock::now();
      std::unique_lock<std::mutex> lock(pause_mutex_);
      pause_cv_.wait(lock, [this]() {
        return !is_paused_.load(std::memory_order_acquire) ||
               is_playonce_.load(std::memory_order_acquire) ||
               is_stopped_.load(std::memory_order_acquire);
      });
      accumulated_pause_duration += (SteadyClock::now() - pause_start);
      if (is_stopped_.load()) {
        break;
      }
    }

    auto task = task_buffer_->WaitForFront(std::chrono::milliseconds(20));
    if (task == nullptr) {
      continue;
    }

    uint64_t sleep_ns = 0;

    if (base_msg_play_time_ns_.load(std::memory_order_relaxed) == 0) {
      const uint64_t first_play_ns = task->msg_play_time_ns();
      base_msg_play_time_ns_.store(first_play_ns, std::memory_order_release);
      base_msg_real_time_ns_.store(task->msg_real_time_ns(),
                                   std::memory_order_release);
      if (first_play_ns > begin_time_ns_) {
        sleep_ns = static_cast<uint64_t>(
            static_cast<double>(first_play_ns - begin_time_ns_) / play_rate_);
        while (sleep_ns > MIN_SLEEP_DURATION_NS && !is_stopped_.load()) {
          std::this_thread::sleep_for(
              std::chrono::nanoseconds(MIN_SLEEP_DURATION_NS));
          sleep_ns -= MIN_SLEEP_DURATION_NS;
        }

        if (is_stopped_.load()) {
          break;
        }

        std::this_thread::sleep_for(std::chrono::nanoseconds(sleep_ns));
      }
      base_steady_time = SteadyClock::now();
      ADEBUG << "base_msg_play_time_ns: " << first_play_ns;
    }

    const uint64_t base_play_ns =
        base_msg_play_time_ns_.load(std::memory_order_relaxed);
    const uint64_t task_interval_ns = static_cast<uint64_t>(
        static_cast<double>(task->msg_play_time_ns() - base_play_ns) /
        play_rate_);
    while (!is_stopped_.load()) {
      if (is_paused_.load(std::memory_order_acquire) &&
          !is_playonce_.load(std::memory_order_acquire)) {
        break;
      }
      const auto target_time = base_steady_time + accumulated_pause_duration +
                               std::chrono::nanoseconds(task_interval_ns);
      const auto now = SteadyClock::now();
      if (now >= target_time) {
        break;
      }
      const auto remaining = target_time - now;
      const auto wait_dur =
          remaining > std::chrono::nanoseconds(MIN_SLEEP_DURATION_NS)
              ? std::chrono::nanoseconds(MIN_SLEEP_DURATION_NS)
              : remaining;
      std::unique_lock<std::mutex> lock(pause_mutex_);
      pause_cv_.wait_for(lock, wait_dur, [this]() {
        return is_paused_.load(std::memory_order_acquire) ||
               is_stopped_.load(std::memory_order_acquire);
      });
    }
    if (is_stopped_.load()) {
      break;
    }
    if (is_paused_.load(std::memory_order_acquire) &&
        !is_playonce_.load(std::memory_order_acquire)) {
      continue;
    }

    if (clock_writer_ != nullptr) {
      const uint64_t play_ns = task->msg_play_time_ns();
      if (play_ns >= last_clock_ns_) {
        last_clock_ns_ = play_ns;
        proto::Clock clock_msg;
        clock_msg.set_clock(play_ns);
        clock_writer_->Write(clock_msg);
      }
    }
    task->Play();
    is_playonce_.store(false, std::memory_order_release);
    last_played_msg_real_time_ns_.store(task->msg_real_time_ns(),
                                        std::memory_order_release);
    task_buffer_->PopFront();
  }
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
