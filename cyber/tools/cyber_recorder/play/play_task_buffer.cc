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

#include "cyber/tools/cyber_recorder/play/play_task_buffer.h"

#include <utility>

namespace apollo {
namespace cyber {
namespace record {

PlayTaskBuffer::PlayTaskBuffer() = default;

PlayTaskBuffer::~PlayTaskBuffer() { Close(); }

size_t PlayTaskBuffer::Size() const {
  std::lock_guard<std::mutex> lck(mutex_);
  return using_heap_ ? heap_tasks_.size() : ordered_tasks_.size();
}

bool PlayTaskBuffer::Empty() const {
  std::lock_guard<std::mutex> lck(mutex_);
  return using_heap_ ? heap_tasks_.empty() : ordered_tasks_.empty();
}

bool PlayTaskBuffer::IsClosed() const {
  std::lock_guard<std::mutex> lck(mutex_);
  return closed_;
}

void PlayTaskBuffer::PromoteIfNeededLocked() {
  if (using_heap_) {
    return;
  }
  while (!ordered_tasks_.empty()) {
    heap_tasks_.push(std::move(ordered_tasks_.front()));
    ordered_tasks_.pop_front();
  }
  using_heap_ = true;
}

void PlayTaskBuffer::Push(const TaskPtr& task) {
  if (task == nullptr) {
    return;
  }
  const uint64_t play_time_ns = task->msg_play_time_ns();
  {
    std::lock_guard<std::mutex> lck(mutex_);
    if (closed_) {
      return;
    }
    Entry entry{play_time_ns, next_seq_++, task};
    if (!using_heap_) {
      if (ordered_tasks_.empty() || play_time_ns >= last_pushed_time_ns_) {
        last_pushed_time_ns_ = play_time_ns;
        ordered_tasks_.push_back(std::move(entry));
      } else {
        PromoteIfNeededLocked();
        heap_tasks_.push(std::move(entry));
      }
    } else {
      heap_tasks_.push(std::move(entry));
    }
  }
  not_empty_cv_.notify_one();
}

PlayTaskBuffer::TaskPtr PlayTaskBuffer::Front() {
  std::lock_guard<std::mutex> lck(mutex_);
  if (using_heap_) {
    return heap_tasks_.empty() ? nullptr : heap_tasks_.top().task;
  }
  return ordered_tasks_.empty() ? nullptr : ordered_tasks_.front().task;
}

PlayTaskBuffer::TaskPtr PlayTaskBuffer::WaitForFront(
    std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lck(mutex_);
  not_empty_cv_.wait_for(lck, timeout, [this]() {
    const bool has_item =
        using_heap_ ? !heap_tasks_.empty() : !ordered_tasks_.empty();
    return has_item || closed_;
  });
  if (using_heap_) {
    return heap_tasks_.empty() ? nullptr : heap_tasks_.top().task;
  }
  return ordered_tasks_.empty() ? nullptr : ordered_tasks_.front().task;
}

bool PlayTaskBuffer::WaitForSpace(size_t max_size,
                                  std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lck(mutex_);
  return not_full_cv_.wait_for(lck, timeout, [this, max_size]() {
    const size_t current =
        using_heap_ ? heap_tasks_.size() : ordered_tasks_.size();
    return current <= max_size || closed_;
  });
}

void PlayTaskBuffer::PopFront() {
  {
    std::lock_guard<std::mutex> lck(mutex_);
    if (using_heap_) {
      if (!heap_tasks_.empty()) {
        heap_tasks_.pop();
        if (heap_tasks_.empty()) {
          using_heap_ = false;
          last_pushed_time_ns_ = 0;
        }
      }
    } else if (!ordered_tasks_.empty()) {
      ordered_tasks_.pop_front();
      if (ordered_tasks_.empty()) {
        last_pushed_time_ns_ = 0;
      }
    }
  }
  not_full_cv_.notify_one();
}

void PlayTaskBuffer::Close() {
  {
    std::lock_guard<std::mutex> lck(mutex_);
    closed_ = true;
  }
  not_empty_cv_.notify_all();
  not_full_cv_.notify_all();
}

void PlayTaskBuffer::Reset() {
  std::lock_guard<std::mutex> lck(mutex_);
  closed_ = false;
  using_heap_ = false;
  last_pushed_time_ns_ = 0;
  next_seq_ = 0;
  ordered_tasks_.clear();
  while (!heap_tasks_.empty()) {
    heap_tasks_.pop();
  }
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
