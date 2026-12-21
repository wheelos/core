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

#include "cyber/record/record_reader.h"

#include <algorithm>
#include <utility>

namespace apollo {
namespace cyber {
namespace record {

using apollo::cyber::proto::Channel;
using apollo::cyber::proto::ChunkBody;
using apollo::cyber::proto::ChunkHeader;
using apollo::cyber::proto::SectionType;

RecordReader::~RecordReader() {}

RecordReader::RecordReader(const std::string& file) {
  file_reader_.reset(new RecordFileReader());
  if (!file_reader_->Open(file)) {
    AERROR << "Failed to open record file: " << file;
    return;
  }
  chunk_.reset(new ChunkBody());
  is_valid_ = true;
  header_ = file_reader_->GetHeader();
  if (file_reader_->ReadIndex()) {
    index_ = file_reader_->GetIndex();
    for (int i = 0; i < index_.indexes_size(); ++i) {
      const auto& single_idx = index_.indexes(i);
      if (single_idx.type() == SectionType::SECTION_CHANNEL) {
        if (!single_idx.has_channel_cache()) {
          AERROR << "Single channel index does not have channel_cache.";
          continue;
        }
        const auto& channel_cache = single_idx.channel_cache();
        channel_info_.insert(
            std::make_pair(channel_cache.name(), channel_cache));
      } else if (single_idx.type() == SectionType::SECTION_CHUNK_HEADER &&
                 single_idx.has_chunk_header_cache()) {
        const auto& ch = single_idx.chunk_header_cache();
        chunk_index_.push_back(
            {ch.begin_time(), ch.end_time(), single_idx.position()});
      }
    }
    chunk_index_sorted_ = !chunk_index_.empty();
    for (size_t i = 1; i < chunk_index_.size(); ++i) {
      if (chunk_index_[i].begin_time < chunk_index_[i - 1].end_time) {
        chunk_index_sorted_ = false;
        break;
      }
    }
  }
  file_reader_->Reset();
}

void RecordReader::Reset() {
  file_reader_->Reset();
  reach_end_ = false;
  needs_initial_seek_ = true;
  used_index_seek_ = false;
  message_index_ = 0;
  chunk_->Clear();
}

bool RecordReader::TrySeekToChunk(uint64_t begin_time) {
  if (!needs_initial_seek_) {
    return true;
  }
  needs_initial_seek_ = false;
  if (begin_time == 0 || !chunk_index_sorted_ || chunk_index_.empty()) {
    return true;
  }
  auto it = std::lower_bound(
      chunk_index_.begin(), chunk_index_.end(), begin_time,
      [](const ChunkIndexEntry& entry, uint64_t ts) {
        return entry.end_time < ts;
      });
  if (it == chunk_index_.end()) {
    reach_end_ = true;
    return false;
  }
  if (it != chunk_index_.begin() && file_reader_->SeekTo(it->position)) {
    used_index_seek_ = true;
  }
  return true;
}

std::set<std::string> RecordReader::GetChannelList() const {
  std::set<std::string> channel_list;
  for (auto& item : channel_info_) {
    channel_list.insert(item.first);
  }
  return channel_list;
}

bool RecordReader::ReadMessage(RecordMessage* message, uint64_t begin_time,
                               uint64_t end_time) {
  if (!is_valid_) {
    return false;
  }

  if (begin_time > header_.end_time() || end_time < header_.begin_time()) {
    return false;
  }

  while (message_index_ < chunk_->messages_size()) {
    auto* next_message = chunk_->mutable_messages(message_index_);
    uint64_t time = next_message->time();
    if (time > end_time) {
      return false;
    }
    ++message_index_;
    if (time < begin_time) {
      continue;
    }

    message->channel_name = std::move(*next_message->mutable_channel_name());
    message->content = std::move(*next_message->mutable_content());
    message->time = time;
    return true;
  }

  ADEBUG << "Read next chunk.";
  if (ReadNextChunk(begin_time, end_time)) {
    ADEBUG << "Read chunk successfully.";
    message_index_ = 0;
    return ReadMessage(message, begin_time, end_time);
  }
  ADEBUG << "No chunk to read.";
  return false;
}

bool RecordReader::ReadNextChunk(uint64_t begin_time, uint64_t end_time) {
  if (!TrySeekToChunk(begin_time)) {
    return false;
  }
  bool skip_next_chunk_body = false;
  while (!reach_end_) {
    Section section;
    if (!file_reader_->ReadSection(&section)) {
      AERROR << "Failed to read section, file: " << file_reader_->GetPath();
      return false;
    }
    switch (section.type) {
      case SectionType::SECTION_INDEX: {
        file_reader_->SkipSection(section.size);
        reach_end_ = true;
        break;
      }
      case SectionType::SECTION_CHANNEL: {
        ADEBUG << "Read channel section of size: " << section.size;
        Channel channel;
        if (!file_reader_->ReadSection<Channel>(section.size, &channel)) {
          AERROR << "Failed to read channel section.";
          return false;
        }
        break;
      }
      case SectionType::SECTION_CHUNK_HEADER: {
        ADEBUG << "Read chunk header section of size: " << section.size;
        ChunkHeader header;
        if (!file_reader_->ReadSection<ChunkHeader>(section.size, &header)) {
          AERROR << "Failed to read chunk header section.";
          return false;
        }
        if (header.end_time() < begin_time) {
          skip_next_chunk_body = true;
        }
        if (header.begin_time() > end_time) {
          return false;
        }
        break;
      }
      case SectionType::SECTION_CHUNK_BODY: {
        if (skip_next_chunk_body) {
          file_reader_->SkipSection(section.size);
          skip_next_chunk_body = false;
          break;
        }

        chunk_->Clear();
        if (!file_reader_->ReadSection<ChunkBody>(section.size, chunk_.get())) {
          AERROR << "Failed to read chunk body section.";
          return false;
        }
        return true;
      }
      default: {
        AERROR << "Invalid section, type: " << section.type
               << ", size: " << section.size;
        return false;
      }
    }
  }
  return false;
}

uint64_t RecordReader::GetMessageNumber(const std::string& channel_name) const {
  auto search = channel_info_.find(channel_name);
  if (search == channel_info_.end()) {
    return 0;
  }
  return search->second.message_number();
}

const std::string& RecordReader::GetMessageType(
    const std::string& channel_name) const {
  auto search = channel_info_.find(channel_name);
  if (search == channel_info_.end()) {
    return kEmptyString;
  }
  return search->second.message_type();
}

const std::string& RecordReader::GetProtoDesc(
    const std::string& channel_name) const {
  auto search = channel_info_.find(channel_name);
  if (search == channel_info_.end()) {
    return kEmptyString;
  }
  return search->second.proto_desc();
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
