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

#ifndef TOOLS_CVT_MONITOR_GENERAL_CHANNEL_MESSAGE_H_
#define TOOLS_CVT_MONITOR_GENERAL_CHANNEL_MESSAGE_H_

#include <atomic>
#include <condition_variable>
#include <memory>
#include <string>
#include <vector>

#include "cyber/cyber.h"
#include "cyber/message/raw_message.h"
#include "cyber/tools/cyber_monitor/general_message_base.h"
#include "cyber/transport/message/pod_message.h"

class CyberTopologyMessage;
class GeneralMessage;

class GeneralChannelMessage : public GeneralMessageBase {
 public:
  enum class ErrorCode {
    NewSubClassFailed = -1,
    CreateNodeFailed = -2,
    CreateReaderFailed = -3,
    MessageTypeIsEmpty = -4,
    ChannelNameOrNodeNameIsEmpty = -5,
    NoCloseChannel = -6
  };

  static const char* ErrCode2Str(ErrorCode errCode);
  static bool IsErrorCode(void* ptr);

  static ErrorCode CastPtr2ErrorCode(void* ptr) {
    assert(IsErrorCode(ptr));
    return static_cast<ErrorCode>(reinterpret_cast<intptr_t>(ptr));
  }
  static GeneralChannelMessage* CastErrorCode2Ptr(ErrorCode errCode) {
    return reinterpret_cast<GeneralChannelMessage*>(
        static_cast<intptr_t>(errCode));
  }

  ~GeneralChannelMessage();

  std::string GetChannelName(void) const {
    std::lock_guard<std::mutex> lock(lifecycle_lock_);
    return channel_name_;
  }

  void set_message_type(const std::string& msgTypeName) {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    message_type_ = msgTypeName;
  }
  std::string message_type(void) const {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    return message_type_;
  }
  void set_proto_desc(const std::string& proto_desc) {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    proto_desc_ = proto_desc;
  }
  bool IsPodChannel(void) const {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    return message_type_ == apollo::cyber::transport::PodMessage::TypeName() ||
           apollo::cyber::transport::IsPodSchemaDescriptor(proto_desc_);
  }
  void set_qos_profile(
      const apollo::cyber::proto::QosProfile& qos_profile) {
    std::lock_guard<std::mutex> lock(metadata_lock_);
    qos_profile_.CopyFrom(qos_profile);
    has_qos_profile_ = true;
  }

  bool is_enabled(void) const {
    std::lock_guard<std::mutex> lock(lifecycle_lock_);
    return channel_reader_ != nullptr;
  }
  bool has_message_come(void) const {
    return has_message_come_.load(std::memory_order_acquire);
  }
  uint64_t msg_seq(void) const {
    return msg_seq_.load(std::memory_order_acquire);
  }

  double frame_ratio(void) override;
  double ComputeFrameRatio(uint64_t now_mono_ns, bool force_enabled = false);
  void RecordMessageArrival(uint64_t now_mono_ns);

  const std::string& NodeName(void) const { return node_name_; }

  void add_reader(const std::string& reader) { DoAdd(&readers_, reader); }
  void del_reader(const std::string& reader) { DoDelete(&readers_, reader); }

  void add_writer(const std::string& writer) { DoAdd(&writers_, writer); }
  void del_writer(const std::string& writer) {
    DoDelete(&writers_, writer);
    if (!writers_.size()) {
      set_has_message_come(false);
    }
  }

  int Render(const Screen* s, int key) override;

  void CloseChannel(void);

  explicit GeneralChannelMessage(apollo::cyber::Node* channel_node,
                                 const std::string& node_name,
                                 RenderableMessage* parent = nullptr)
      : GeneralMessageBase(parent),
        current_state_(State::ShowDebugString),
        has_message_come_(false),
        message_type_(),
        proto_desc_(),
        has_qos_profile_(false),
        frame_counter_(0),
        msg_seq_(0),
        msg_time_ns_(0),
        time_last_calc_ns_(0),
        channel_node_(channel_node),
        node_name_(node_name),
        channel_name_(),
        readers_(),
        writers_(),
        channel_message_(nullptr),
        channel_reader_(nullptr),
        callback_state_(nullptr),
        lifecycle_lock_(),
        lifecycle_cv_(),
        lifecycle_state_(ChannelLifecycle::Closed),
        metadata_lock_(),
        inner_lock_(),
        raw_msg_class_(nullptr),
        rendered_msg_seq_(0),
        rendered_width_(0),
        rendered_lines_(0),
        parsed_ok_(false),
        has_rendered_msg_(false) {}

 private:
  struct CallbackState;
  enum class ChannelLifecycle { Closed, Opening, Open, Closing };

  GeneralChannelMessage(const GeneralChannelMessage&) = delete;
  GeneralChannelMessage& operator=(const GeneralChannelMessage&) = delete;

  static void DoDelete(std::vector<std::string>* vec, const std::string& str) {
    for (auto iter = vec->begin(); iter != vec->end(); ++iter) {
      if (*iter == str) {
        vec->erase(iter);
        break;
      }
    }
  }

  static void DoAdd(std::vector<std::string>* vec, const std::string& str) {
    for (const auto& item : *vec) {
      if (item == str) {
        return;
      }
    }

    vec->emplace_back(str);
  }

  void UpdateRawMessage(
      const std::shared_ptr<apollo::cyber::message::RawMessage>& raw_msg) {
    {
      std::lock_guard<std::mutex> _g(inner_lock_);
      channel_message_ = raw_msg;
    }
    RecordMessageArrival(apollo::cyber::Time::MonoTime().ToNanosecond());
  }

  void UpdatePodMessage(
      const std::shared_ptr<apollo::cyber::transport::PodMessage>& pod_msg) {
    {
      std::lock_guard<std::mutex> _g(inner_lock_);
      pod_message_ = pod_msg;
    }
    RecordMessageArrival(apollo::cyber::Time::MonoTime().ToNanosecond());
  }

  std::shared_ptr<apollo::cyber::message::RawMessage> CopyMsgPtr(void) const {
    decltype(channel_message_) channel_msg;
    {
      std::lock_guard<std::mutex> g(inner_lock_);
      channel_msg = channel_message_;
    }
    return channel_msg;
  }

  std::shared_ptr<apollo::cyber::transport::PodMessage> CopyPodMsgPtr(
      void) const {
    decltype(pod_message_) pod_msg;
    {
      std::lock_guard<std::mutex> g(inner_lock_);
      pod_msg = pod_message_;
    }
    return pod_msg;
  }

  GeneralChannelMessage* OpenChannel(const std::string& channel_name);

  void RenderDebugString(const Screen* s, int key, int* line_no);
  void RenderInfo(const Screen* s, int key, int* line_no);

  void set_has_message_come(bool b) {
    has_message_come_.store(b, std::memory_order_release);
  }

  enum class State { ShowDebugString, ShowInfo } current_state_;

  std::atomic<bool> has_message_come_;
  std::string message_type_;
  std::string proto_desc_;
  apollo::cyber::proto::QosProfile qos_profile_;
  bool has_qos_profile_;
  std::atomic<int> frame_counter_;
  std::atomic<uint64_t> msg_seq_;
  std::atomic<uint64_t> msg_time_ns_;
  uint64_t time_last_calc_ns_;

  apollo::cyber::Node* channel_node_;

  std::string node_name_;
  std::string channel_name_;

  std::vector<std::string> readers_;
  std::vector<std::string> writers_;

  std::shared_ptr<apollo::cyber::message::RawMessage> channel_message_;
  std::shared_ptr<apollo::cyber::transport::PodMessage> pod_message_;
  std::shared_ptr<apollo::cyber::ReaderBase> channel_reader_;
  std::shared_ptr<CallbackState> callback_state_;
  mutable std::mutex lifecycle_lock_;
  std::condition_variable lifecycle_cv_;
  ChannelLifecycle lifecycle_state_;
  mutable std::mutex metadata_lock_;
  mutable std::mutex inner_lock_;

  google::protobuf::Message* raw_msg_class_;
  uint64_t rendered_msg_seq_;
  int rendered_width_;
  int rendered_lines_;
  bool parsed_ok_;
  bool has_rendered_msg_;

  friend class CyberTopologyMessage;
  friend class GeneralMessage;
};  // GeneralChannelMessage

#endif  // TOOLS_CVT_MONITOR_GENERAL_CHANNEL_MESSAGE_H_
