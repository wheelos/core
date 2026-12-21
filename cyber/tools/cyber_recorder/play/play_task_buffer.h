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

#ifndef CYBER_TOOLS_CYBER_RECORDER_PLAYER_PLAY_TASK_BUFFER_H_
#define CYBER_TOOLS_CYBER_RECORDER_PLAYER_PLAY_TASK_BUFFER_H_

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <queue>
#include <vector>

#include "cyber/tools/cyber_recorder/play/play_task.h"

namespace apollo {
namespace cyber {
namespace record {

class PlayTaskBuffer {
 public:
  using TaskPtr = std::shared_ptr<PlayTask>;

  PlayTaskBuffer();
  virtual ~PlayTaskBuffer();

  size_t Size() const;
  bool Empty() const;
  bool IsClosed() const;

  void Push(const TaskPtr& task);
  TaskPtr Front();
  TaskPtr WaitForFront(std::chrono::milliseconds timeout);
  bool WaitForSpace(size_t max_size, std::chrono::milliseconds timeout);
  void PopFront();
  void Close();
  void Reset();

 private:
  struct Entry {
    uint64_t play_time_ns;
    uint64_t seq;
    TaskPtr task;
  };
  struct EntryGreater {
    bool operator()(const Entry& lhs, const Entry& rhs) const {
      if (lhs.play_time_ns != rhs.play_time_ns) {
        return lhs.play_time_ns > rhs.play_time_ns;
      }
      return lhs.seq > rhs.seq;
    }
  };

  void PromoteIfNeededLocked();

  std::deque<Entry> ordered_tasks_;
  std::priority_queue<Entry, std::vector<Entry>, EntryGreater> heap_tasks_;
  bool using_heap_ = false;
  bool closed_ = false;
  uint64_t next_seq_ = 0;
  uint64_t last_pushed_time_ns_ = 0;
  mutable std::mutex mutex_;
  std::condition_variable not_empty_cv_;
  std::condition_variable not_full_cv_;
};

}  // namespace record
}  // namespace cyber
}  // namespace apollo

#endif  // CYBER_TOOLS_CYBER_RECORDER_PLAYER_PLAY_TASK_BUFFER_H_
