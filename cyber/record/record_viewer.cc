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

#include "cyber/record/record_viewer.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "cyber/common/log.h"

namespace apollo {
namespace cyber {
namespace record {

RecordViewer::RecordViewer(const RecordReaderPtr& reader, uint64_t begin_time,
                           uint64_t end_time,
                           const std::set<std::string>& channels)
    : begin_time_(begin_time),
      end_time_(end_time),
      channels_(channels),
      readers_({reader}) {
  Init();
  UpdateTime();
}

RecordViewer::RecordViewer(const std::vector<RecordReaderPtr>& readers,
                           uint64_t begin_time, uint64_t end_time,
                           const std::set<std::string>& channels)
    : begin_time_(begin_time),
      end_time_(end_time),
      channels_(channels),
      readers_(readers) {
  Init();
  UpdateTime();
}

bool RecordViewer::IsValid() const {
  if (begin_time_ > end_time_) {
    AERROR << "Begin time must be earlier than end time"
           << ", begin_time=" << begin_time_ << ", end_time=" << end_time_;
    return false;
  }
  return true;
}

bool RecordViewer::Update(RecordMessage* message) {
  bool find = false;
  do {
    if (msg_buffer_.empty() && !FillBuffer()) {
      break;
    }
    BufferEntry entry = std::move(const_cast<BufferEntry&>(msg_buffer_.top()));
    msg_buffer_.pop();
    if (channels_.empty() || channels_.count(entry.msg.channel_name) == 1) {
      *message = std::move(entry.msg);
      find = true;
    }
  } while (!find);

  return find;
}

RecordViewer::Iterator RecordViewer::begin() { return Iterator(this); }

RecordViewer::Iterator RecordViewer::end() { return Iterator(this, true); }

void RecordViewer::Init() {
  // Init the channel list
  for (auto& reader : readers_) {
    auto all_channel = reader->GetChannelList();
    if (channels_.empty()) {
      channel_list_.insert(all_channel.begin(), all_channel.end());
    } else {
      std::set_intersection(all_channel.begin(), all_channel.end(),
                            channels_.begin(), channels_.end(),
                            std::inserter(channel_list_, channel_list_.end()));
    }
  }
  readers_finished_.resize(readers_.size(), false);

  // Sort the readers
  std::sort(readers_.begin(), readers_.end(),
            [](const RecordReaderPtr& lhs, const RecordReaderPtr& rhs) {
              const auto& lhs_header = lhs->GetHeader();
              const auto& rhs_header = rhs->GetHeader();
              if (lhs_header.begin_time() == rhs_header.begin_time()) {
                return lhs_header.end_time() < rhs_header.end_time();
              }
              return lhs_header.begin_time() < rhs_header.begin_time();
            });
}

void RecordViewer::Reset() {
  for (auto& reader : readers_) {
    reader->Reset();
  }
  std::fill(readers_finished_.begin(), readers_finished_.end(), false);
  curr_begin_time_ = begin_time_;
  next_seq_ = 0;
  while (!msg_buffer_.empty()) {
    msg_buffer_.pop();
  }
}

void RecordViewer::UpdateTime() {
  uint64_t min_begin_time = std::numeric_limits<uint64_t>::max();
  uint64_t max_end_time = 0;

  for (auto& reader : readers_) {
    if (!reader->IsValid()) {
      continue;
    }
    const auto& header = reader->GetHeader();
    if (min_begin_time > header.begin_time()) {
      min_begin_time = header.begin_time();
    }
    if (max_end_time < header.end_time()) {
      max_end_time = header.end_time();
    }
  }

  if (begin_time_ < min_begin_time) {
    begin_time_ = min_begin_time;
  }

  if (end_time_ > max_end_time) {
    end_time_ = max_end_time;
  }

  curr_begin_time_ = begin_time_;
}

bool RecordViewer::FillBuffer() {
  while (curr_begin_time_ <= end_time_ && msg_buffer_.size() < kBufferMinSize) {
    uint64_t this_begin_time = curr_begin_time_;
    uint64_t this_end_time = this_begin_time + kStepTimeNanoSec;
    if (this_end_time > end_time_) {
      this_end_time = end_time_;
    }

    for (size_t i = 0; i < readers_.size(); ++i) {
      if (!readers_finished_[i] &&
          readers_[i]->GetHeader().end_time() < this_begin_time) {
        readers_finished_[i] = true;
        readers_[i]->Reset();
      }
    }

    for (size_t i = 0; i < readers_.size(); ++i) {
      if (readers_finished_[i]) {
        continue;
      }
      auto& reader = readers_[i];
      while (true) {
        RecordMessage record_msg;
        if (!reader->ReadMessage(&record_msg, this_begin_time,
                                 this_end_time)) {
          break;
        }
        const uint64_t ts = record_msg.time;
        msg_buffer_.push(BufferEntry{ts, next_seq_++, std::move(record_msg)});
      }
    }

    // because ReadMessage of RecordReader is closed interval, so we add 1 here
    curr_begin_time_ = this_end_time + 1;
  }

  return !msg_buffer_.empty();
}

RecordViewer::Iterator::Iterator(RecordViewer* viewer, bool end)
    : end_(end), viewer_(viewer) {
  if (end_) {
    return;
  }
  viewer_->Reset();
  if (!viewer_->IsValid() || !viewer_->Update(&message_instance_)) {
    end_ = true;
  }
}

bool RecordViewer::Iterator::operator==(Iterator const& other) const {
  if (other.end_) {
    return end_;
  }
  return index_ == other.index_ && viewer_ == other.viewer_;
}

bool RecordViewer::Iterator::operator!=(const Iterator& rhs) const {
  return !(*this == rhs);
}

RecordViewer::Iterator& RecordViewer::Iterator::operator++() {
  index_++;
  if (!viewer_->Update(&message_instance_)) {
    end_ = true;
  }
  return *this;
}

RecordViewer::Iterator::pointer RecordViewer::Iterator::operator->() {
  return &message_instance_;
}

RecordViewer::Iterator::reference RecordViewer::Iterator::operator*() {
  return message_instance_;
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
