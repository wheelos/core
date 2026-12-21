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

#include "cyber/tools/cyber_monitor/general_channel_message.h"

#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include "cyber/proto/role_attributes.pb.h"
#include "cyber/record/record_message.h"
#include "cyber/tools/cyber_monitor/general_message.h"
#include "cyber/tools/cyber_monitor/screen.h"

namespace {
constexpr int ReaderWriterOffset = 4;
using apollo::cyber::record::kGB;
using apollo::cyber::record::kKB;
using apollo::cyber::record::kMB;
}  // namespace

struct GeneralChannelMessage::CallbackState {
  class CallbackLease {
   public:
    explicit CallbackLease(CallbackState* state) : state_(state) {}
    ~CallbackLease() { state_->Release(); }

    CallbackLease(const CallbackLease&) = delete;
    CallbackLease& operator=(const CallbackLease&) = delete;

   private:
    CallbackState* state_;
  };

  explicit CallbackState(GeneralChannelMessage* message) : message(message) {}

  GeneralChannelMessage* Acquire() {
    std::lock_guard<std::mutex> lock(mutex);
    if (message == nullptr) {
      return nullptr;
    }
    ++active_callbacks;
    return message;
  }

  void Release() {
    std::lock_guard<std::mutex> lock(mutex);
    if (--active_callbacks == 0) {
      callbacks_done.notify_all();
    }
  }

  void Disable() {
    std::lock_guard<std::mutex> lock(mutex);
    message = nullptr;
  }

  void WaitForCallbacks() {
    std::unique_lock<std::mutex> lock(mutex);
    callbacks_done.wait(lock, [this] { return active_callbacks == 0; });
  }

  std::mutex mutex;
  std::condition_variable callbacks_done;
  GeneralChannelMessage* message;
  std::size_t active_callbacks = 0;
};

GeneralChannelMessage::~GeneralChannelMessage() {
  CloseChannel();
  channel_message_.reset();
  if (raw_msg_class_) {
    delete raw_msg_class_;
    raw_msg_class_ = nullptr;
  }
}

void GeneralChannelMessage::CloseChannel() {
  decltype(channel_reader_) channel_reader;
  decltype(callback_state_) callback_state;
  std::string channel_name;
  {
    std::unique_lock<std::mutex> lock(lifecycle_lock_);
    lifecycle_cv_.wait(lock, [this] {
      return lifecycle_state_ != ChannelLifecycle::Opening &&
             lifecycle_state_ != ChannelLifecycle::Closing;
    });
    if (lifecycle_state_ == ChannelLifecycle::Closed) {
      return;
    }

    lifecycle_state_ = ChannelLifecycle::Closing;
    channel_reader = std::move(channel_reader_);
    callback_state = std::move(callback_state_);
    channel_name = channel_name_;
  }

  callback_state->Disable();
  channel_reader.reset();
  channel_node_->DeleteReader(channel_name);
  callback_state->WaitForCallbacks();

  {
    std::lock_guard<std::mutex> lock(lifecycle_lock_);
    lifecycle_state_ = ChannelLifecycle::Closed;
  }
  lifecycle_cv_.notify_all();
}

const char* GeneralChannelMessage::ErrCode2Str(
    GeneralChannelMessage::ErrorCode errCode) {
  const char* ret;
  switch (errCode) {
    case GeneralChannelMessage::ErrorCode::NewSubClassFailed:
      ret = "Cannot Create Parser Object";
      break;

    case GeneralChannelMessage::ErrorCode::CreateNodeFailed:
      ret = "Cannot Create Cyber Node";
      break;

    case GeneralChannelMessage::ErrorCode::CreateReaderFailed:
      ret = "Cannot Create Cyber Reader";
      break;

    case GeneralChannelMessage::ErrorCode::MessageTypeIsEmpty:
      ret = "Message Type is Empty";
      break;

    case GeneralChannelMessage::ErrorCode::ChannelNameOrNodeNameIsEmpty:
      ret = "Channel Name or Node Name is Empty";
      break;

    case GeneralChannelMessage::ErrorCode::NoCloseChannel:
      ret = "No Close Channel";
      break;

    default:
      ret = "Unknown Error Code";
  }
  return ret;
}

bool GeneralChannelMessage::IsErrorCode(void* ptr) {
  GeneralChannelMessage::ErrorCode err =
      (GeneralChannelMessage::ErrorCode)(reinterpret_cast<intptr_t>(ptr));
  switch (err) {
    case ErrorCode::NewSubClassFailed:
    case ErrorCode::CreateNodeFailed:
    case ErrorCode::CreateReaderFailed:
    case ErrorCode::MessageTypeIsEmpty:
    case ErrorCode::ChannelNameOrNodeNameIsEmpty:
    case ErrorCode::NoCloseChannel:
      return true;

    default: {
    }
  }
  return false;
}

void GeneralChannelMessage::RecordMessageArrival(uint64_t now_mono_ns) {
  msg_time_ns_.store(now_mono_ns, std::memory_order_relaxed);
  frame_counter_.fetch_add(1, std::memory_order_relaxed);
  msg_seq_.fetch_add(1, std::memory_order_release);
  has_message_come_.store(true, std::memory_order_release);
}

double GeneralChannelMessage::ComputeFrameRatio(uint64_t now_mono_ns,
                                                bool force_enabled) {
  if ((!force_enabled && !is_enabled()) || !has_message_come()) {
    frame_ratio_ = 0.0;
    return 0.0;
  }
  if (time_last_calc_ns_ == 0 || now_mono_ns < time_last_calc_ns_) {
    const bool jumped_backwards =
        (time_last_calc_ns_ != 0 && now_mono_ns < time_last_calc_ns_);
    time_last_calc_ns_ = now_mono_ns;
    if (jumped_backwards) {
      frame_counter_.store(0, std::memory_order_relaxed);
    }
    return frame_ratio_;
  }
  const uint64_t interval_ns = now_mono_ns - time_last_calc_ns_;
  if (interval_ns > 1000000000ULL) {
    const int count = frame_counter_.exchange(0, std::memory_order_relaxed);
    time_last_calc_ns_ = now_mono_ns;
    if (count <= 0) {
      frame_ratio_ = 0.0;
      return 0.0;
    }
    frame_ratio_ = static_cast<double>(count) /
                   (static_cast<double>(interval_ns) * 1e-9);
  }
  return frame_ratio_;
}

double GeneralChannelMessage::frame_ratio(void) {
  return ComputeFrameRatio(apollo::cyber::Time::MonoTime().ToNanosecond());
}

GeneralChannelMessage* GeneralChannelMessage::OpenChannel(
    const std::string& channel_name) {
  if (channel_name.empty() || node_name_.empty()) {
    return CastErrorCode2Ptr(ErrorCode::ChannelNameOrNodeNameIsEmpty);
  }
  if (channel_node_ == nullptr) {
    return CastErrorCode2Ptr(ErrorCode::CreateNodeFailed);
  }

  {
    std::lock_guard<std::mutex> lock(lifecycle_lock_);
    if (lifecycle_state_ != ChannelLifecycle::Closed) {
      return CastErrorCode2Ptr(ErrorCode::NoCloseChannel);
    }
    lifecycle_state_ = ChannelLifecycle::Opening;
  }

  auto callback_state = std::make_shared<CallbackState>(this);
  apollo::cyber::proto::RoleAttributes role_attr;
  role_attr.set_channel_name(channel_name);
  bool is_pod = false;
  {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    if (!message_type_.empty()) {
      role_attr.set_message_type(message_type_);
    }
    if (!proto_desc_.empty()) {
      role_attr.set_proto_desc(proto_desc_);
    }
    if (has_qos_profile_) {
      role_attr.mutable_qos_profile()->CopyFrom(qos_profile_);
    }
    is_pod =
        message_type_ == apollo::cyber::transport::PodMessage::TypeName() ||
        apollo::cyber::transport::IsPodSchemaDescriptor(proto_desc_);
  }

  std::shared_ptr<apollo::cyber::ReaderBase> channel_reader;
  if (is_pod) {
    auto callback =
        [callback_state](
            const std::shared_ptr<apollo::cyber::transport::PodMessage>&
                pod_msg) {
          auto* message = callback_state->Acquire();
          if (message == nullptr) {
            return;
          }
          CallbackState::CallbackLease callback_lease(callback_state.get());
          message->UpdatePodMessage(pod_msg);
        };
    channel_reader =
        channel_node_->CreateReader<apollo::cyber::transport::PodMessage>(
            role_attr, callback);
  } else {
    auto callback = [callback_state](
                        const std::shared_ptr<
                            apollo::cyber::message::RawMessage>& raw_msg) {
      auto* message = callback_state->Acquire();
      if (message == nullptr) {
        return;
      }
      CallbackState::CallbackLease callback_lease(callback_state.get());
      message->UpdateRawMessage(raw_msg);
    };
    channel_reader =
        channel_node_->CreateReader<apollo::cyber::message::RawMessage>(
            role_attr, callback);
  }
  if (channel_reader == nullptr) {
    callback_state->Disable();
    callback_state->WaitForCallbacks();
    {
      std::lock_guard<std::mutex> lock(lifecycle_lock_);
      lifecycle_state_ = ChannelLifecycle::Closed;
    }
    lifecycle_cv_.notify_all();
    return CastErrorCode2Ptr(ErrorCode::CreateReaderFailed);
  }

  {
    std::lock_guard<std::mutex> lock(lifecycle_lock_);
    channel_reader_ = std::move(channel_reader);
    callback_state_ = std::move(callback_state);
    channel_name_ = channel_name;
    lifecycle_state_ = ChannelLifecycle::Open;
  }
  lifecycle_cv_.notify_all();
  return this;
}

int GeneralChannelMessage::Render(const Screen* s, int key) {
  switch (key) {
    case 'b':
    case 'B':
      current_state_ = State::ShowDebugString;
      break;

    case 'i':
    case 'I':
      current_state_ = State::ShowInfo;
      break;

    default: {
    }
  }

  clear();

  int line_no = 0;

  s->SetCurrentColor(Screen::WHITE_BLACK);
  s->AddStr(0, line_no++, "ChannelName: ");
  s->AddStr(GetChannelName().c_str());

  s->AddStr(0, line_no++, "MessageType: ");
  s->AddStr(message_type().c_str());

  if (is_enabled()) {
    switch (current_state_) {
      case State::ShowDebugString:
        RenderDebugString(s, key, &line_no);
        break;
      case State::ShowInfo:
        RenderInfo(s, key, &line_no);
        break;
    }
  } else {
    s->AddStr(0, line_no++, "Channel has been closed");
  }
  s->ClearCurrentColor();

  return line_no;
}

void GeneralChannelMessage::RenderInfo(const Screen* s, int key, int* line_no) {
  page_item_count_ = std::max(1, s->Height() - *line_no);
  pages_ = static_cast<int>(readers_.size() + writers_.size() + *line_no) /
               page_item_count_ +
           1;
  SplitPages(key);

  bool has_reader = true;
  std::vector<std::string>* vec = &readers_;

  auto iter = vec->cbegin();
  unsigned int y = page_index_ * page_item_count_;
  if (y < vec->size()) {
    for (unsigned i = 0; i < y; ++i) {
      ++iter;
    }
  } else {
    y -= static_cast<unsigned int>(vec->size());
    vec = &writers_;
    iter = vec->cbegin();
    while (iter != vec->cend() && y) {
      ++iter;
      --y;
    }

    has_reader = false;
  }

  if (has_reader) {
    s->AddStr(0, (*line_no)++, "Readers:");
    for (; iter != vec->cend(); ++iter) {
      s->AddStr(ReaderWriterOffset, (*line_no)++, iter->c_str());
    }

    ++(*line_no);
    vec = &writers_;
    iter = vec->cbegin();
  }

  s->AddStr(0, (*line_no)++, "Writers:");
  for (; iter != vec->cend(); ++iter) {
    s->AddStr(ReaderWriterOffset, (*line_no)++, iter->c_str());
  }
}

void GeneralChannelMessage::RenderDebugString(const Screen* s, int key,
                                              int* line_no) {
  if (has_message_come()) {
    if (IsPodChannel()) {
      s->AddStr(0, (*line_no)++, "FrameRatio: ");
      std::ostringstream out_str;
      out_str << std::fixed << std::setprecision(FrameRatio_Precision)
              << frame_ratio();
      s->AddStr(out_str.str().c_str());

      auto pod_msg = CopyPodMsgPtr();
      if (pod_msg == nullptr || pod_msg->header() == nullptr) {
        s->AddStr(0, (*line_no)++, "No PodMessage header available");
        return;
      }
      const auto* hdr = pod_msg->header();
      out_str.str("");
      out_str << "PodMessage frame_id=" << hdr->frame_id
              << " timestamp_ns=" << hdr->timestamp_ns;
      s->AddStr(0, (*line_no)++, out_str.str().c_str());
      out_str.str("");
      out_str << "payload_size=" << hdr->payload_size << " Bytes"
              << " schema_hash=" << hdr->schema_hash;
      s->AddStr(0, (*line_no)++, out_str.str().c_str());
      return;
    }

    if (raw_msg_class_ == nullptr) {
      auto rawFactory = apollo::cyber::message::ProtobufFactory::Instance();
      raw_msg_class_ = rawFactory->GenerateMessageByType(message_type());
    }

    if (raw_msg_class_ == nullptr) {
      s->AddStr(0, (*line_no)++, "Cannot Generate Message by Message Type");
    } else {
      s->AddStr(0, (*line_no)++, "FrameRatio: ");

      std::ostringstream out_str;
      out_str << std::fixed << std::setprecision(FrameRatio_Precision)
              << frame_ratio();
      s->AddStr(out_str.str().c_str());

      decltype(channel_message_) channel_msg = CopyMsgPtr();
      if (channel_msg == nullptr) {
        s->AddStr(0, (*line_no)++, "No Message Came");
        return;
      }

      if (channel_msg->message.size()) {
        s->AddStr(0, (*line_no)++, "RawMessage Size: ");
        out_str.str("");
        out_str << channel_msg->message.size() << " Bytes";
        if (channel_msg->message.size() >= kGB) {
          out_str << " ("
                  << static_cast<float>(channel_msg->message.size()) / kGB
                  << " GB)";
        } else if (channel_msg->message.size() >= kMB) {
          out_str << " ("
                  << static_cast<float>(channel_msg->message.size()) / kMB
                  << " MB)";
        } else if (channel_msg->message.size() >= kKB) {
          out_str << " ("
                  << static_cast<float>(channel_msg->message.size()) / kKB
                  << " KB)";
        }
        s->AddStr(out_str.str().c_str());

        const uint64_t current_seq = msg_seq();
        const bool message_changed =
            !has_rendered_msg_ || current_seq != rendered_msg_seq_;
        if (message_changed) {
          parsed_ok_ = raw_msg_class_->ParseFromString(channel_msg->message);
          rendered_msg_seq_ = current_seq;
          has_rendered_msg_ = true;
        }
        if (parsed_ok_) {
          if (message_changed || rendered_width_ != s->Width()) {
            rendered_lines_ = LineCount(*raw_msg_class_, s->Width());
            rendered_width_ = s->Width();
          }
          page_item_count_ = std::max(1, s->Height() - *line_no);
          pages_ = rendered_lines_ / page_item_count_ + 1;
          SplitPages(key);
          int jump_lines = page_index_ * page_item_count_;
          jump_lines <<= 2;
          jump_lines /= 5;
          GeneralMessageBase::PrintMessage(this, *raw_msg_class_, &jump_lines,
                                           s, line_no, 0);
        } else {
          s->AddStr(0, (*line_no)++, "Cannot parse the raw message");
        }
      } else {
        s->AddStr(0, (*line_no)++, "The size of this raw Message is Zero");
      }
    }
  } else {
    s->AddStr(0, (*line_no)++, "No Message Came");
  }
}
