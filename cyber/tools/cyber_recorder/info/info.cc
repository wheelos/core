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

#include "cyber/tools/cyber_recorder/info/info.h"

#include <cstdio>
#include <iostream>

#include "cyber/record/record_message.h"

namespace apollo {
namespace cyber {
namespace record {

namespace {

std::string JsonEscape(const std::string& input) {
  std::string out;
  out.reserve(input.size() + 2);
  for (unsigned char ch : input) {
    switch (ch) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (ch < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
          out += buf;
        } else {
          out.push_back(static_cast<char>(ch));
        }
        break;
    }
  }
  return out;
}

}  // namespace

using apollo::cyber::proto::ChannelCache;
using apollo::cyber::record::kGB;
using apollo::cyber::record::kKB;
using apollo::cyber::record::kMB;

Info::Info() {}

Info::~Info() {}

bool Info::Display(const std::string& file, bool json_output) {
  RecordFileReader file_reader;
  if (!file_reader.Open(file, RecordFileReader::OpenMode::kLightweight)) {
    AERROR << "open record file error. file: " << file;
    return false;
  }
  proto::Header hdr = file_reader.GetHeader();
  auto duration_s =
      hdr.end_time() >= hdr.begin_time()
          ? static_cast<double>(hdr.end_time() - hdr.begin_time()) / 1e9
          : 0.0;

  if (json_output) {
    if (!file_reader.ReadIndex()) {
      AERROR << "read index section of the file fail. file: " << file;
      file_reader.Close();
      return false;
    }
    std::ios_base::fmtflags old_flags = std::cout.flags();
    std::cout << std::fixed << std::setprecision(6);
    std::cout << "{\n"
              << "  \"record_file\": \"" << JsonEscape(file) << "\",\n"
              << "  \"version\": \"" << hdr.major_version() << "."
              << hdr.minor_version() << "\",\n"
              << "  \"duration_s\": " << duration_s << ",\n"
              << "  \"begin_time_ns\": " << hdr.begin_time() << ",\n"
              << "  \"end_time_ns\": " << hdr.end_time() << ",\n"
              << "  \"size_bytes\": " << hdr.size() << ",\n"
              << "  \"is_complete\": " << (hdr.is_complete() ? "true" : "false")
              << ",\n"
              << "  \"message_number\": " << hdr.message_number() << ",\n"
              << "  \"channel_number\": " << hdr.channel_number() << ",\n"
              << "  \"channels\": [";
    const proto::Index& idx = file_reader.GetIndex();
    bool first = true;
    for (int i = 0; i < idx.indexes_size(); ++i) {
      const auto& entry = idx.indexes(i);
      if (entry.type() != proto::SectionType::SECTION_CHANNEL ||
          !entry.has_channel_cache()) {
        continue;
      }
      const ChannelCache& cache = entry.channel_cache();
      if (!first) {
        std::cout << ",";
      }
      first = false;
      std::cout << "\n    {\"name\": \"" << JsonEscape(cache.name())
                << "\", \"message_number\": " << cache.message_number()
                << ", \"message_type\": \"" << JsonEscape(cache.message_type())
                << "\"}";
    }
    if (!first) {
      std::cout << "\n  ";
    }
    std::cout << "]\n}\n";
    std::cout.flags(old_flags);
    file_reader.Close();
    return true;
  }

  std::cout << setiosflags(std::ios::left);
  std::cout << setiosflags(std::ios::fixed);

  int w = 16;
  // file name
  std::cout << std::setw(w) << "record_file: " << file << std::endl;

  // version
  std::cout << std::setw(w) << "version: " << hdr.major_version() << "."
            << hdr.minor_version() << std::endl;

  // time and duration
  uint64_t begin_s = hdr.begin_time() / 1000000000ULL;
  uint64_t end_s = hdr.end_time() / 1000000000ULL;
  auto begin_time_str = UnixSecondsToString(begin_s);
  auto end_time_str = UnixSecondsToString(end_s);
  std::cout << std::setw(w) << "duration: " << duration_s << " Seconds"
            << std::endl;
  std::cout << std::setw(w) << "begin_time: " << begin_time_str << std::endl;
  std::cout << std::setw(w) << "end_time: " << end_time_str << std::endl;

  // size
  std::cout << std::setw(w) << "size: " << hdr.size() << " Bytes";
  if (hdr.size() >= kGB) {
    std::cout << " (" << static_cast<float>(hdr.size()) / kGB << " GB)";
  } else if (hdr.size() >= kMB) {
    std::cout << " (" << static_cast<float>(hdr.size()) / kMB << " MB)";
  } else if (hdr.size() >= kKB) {
    std::cout << " (" << static_cast<float>(hdr.size()) / kKB << " KB)";
  }
  std::cout << std::endl;

  // is_complete
  std::cout << std::setw(w) << "is_complete:";
  if (hdr.is_complete()) {
    std::cout << "true";
  } else {
    std::cout << "false";
  }
  std::cout << std::endl;

  // message_number
  std::cout << std::setw(w) << "message_number: " << hdr.message_number()
            << std::endl;

  // channel_number
  std::cout << std::setw(w) << "channel_number: " << hdr.channel_number()
            << std::endl;

  // read index section
  if (!file_reader.ReadIndex()) {
    AERROR << "read index section of the file fail. file: " << file;
    return false;
  }

  // channel info
  std::cout << std::setw(w) << "channel_info: " << std::endl;
  const proto::Index& idx = file_reader.GetIndex();
  for (int i = 0; i < idx.indexes_size(); ++i) {
    const auto& entry = idx.indexes(i);
    if (entry.type() != proto::SectionType::SECTION_CHANNEL ||
        !entry.has_channel_cache()) {
      continue;
    }
    const ChannelCache& cache = entry.channel_cache();
    std::cout << std::setw(w) << "";
    std::cout << resetiosflags(std::ios::right);
    std::cout << std::setw(50) << cache.name();
    std::cout << setiosflags(std::ios::right);
    std::cout << std::setw(8) << cache.message_number();
    std::cout << std::setw(0) << " messages: ";
    std::cout << cache.message_type();
    std::cout << std::endl;
  }
  file_reader.Close();
  return true;
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
