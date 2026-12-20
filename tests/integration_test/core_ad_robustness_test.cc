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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/cyber.h"
#include "cyber/message/raw_message.h"
#include "cyber/metrics/metrics.h"
#include "cyber/transport/message/pod_message.h"
#include "examples/proto/examples.pb.h"
#include "tests/integration_test/examples_test_utils.h"

namespace apollo {
namespace cyber {
namespace {

using examples::proto::Chatter;
using examples::proto::Driver;
using examples::test::kWarmupSeqBase;
using examples::test::MakePayload;
using examples::test::MakeReaderConfig;
using examples::test::UniqueName;
using examples::test::WaitFor;
using message::RawMessage;
using transport::PodChunkHeader;
using transport::PodMessage;

TEST(CoreAdRobustnessTest, RawMessagePreservesEmbeddedNullBytes) {
  const std::string channel = UniqueName("raw_binary");
  const std::string payload = MakePayload(2048, 0x3C);
  ASSERT_NE(payload.find('\0'), std::string::npos);

  std::mutex mutex;
  bool got_payload = false;
  std::string received;

  auto reader_node = CreateNode(UniqueName("raw_reader"));
  auto reader = reader_node->CreateReader<RawMessage>(
      channel, [&](const std::shared_ptr<RawMessage>& msg) {
        std::lock_guard<std::mutex> lock(mutex);
        if (msg->message != "warmup") {
          received = msg->message;
          got_payload = true;
        }
      });
  ASSERT_NE(reader, nullptr);

  auto writer_node = CreateNode(UniqueName("raw_writer"));
  auto writer = writer_node->CreateWriter<RawMessage>(channel);
  ASSERT_NE(writer, nullptr);

  ASSERT_TRUE(WaitFor([&]() { return reader->HasWriter(); },
                      std::chrono::seconds(2)));
  ASSERT_TRUE(writer->Write(std::make_shared<RawMessage>(payload)));
  ASSERT_TRUE(WaitFor(
      [&]() {
        std::lock_guard<std::mutex> lock(mutex);
        return got_payload;
      },
      std::chrono::seconds(3)));

  std::lock_guard<std::mutex> lock(mutex);
  EXPECT_EQ(received.size(), payload.size());
  EXPECT_EQ(received, payload);
}

TEST(CoreAdRobustnessTest, ReaderObservePullModeTracksLatestMessage) {
  const std::string channel = UniqueName("observe_pull");
  auto reader_node = CreateNode(UniqueName("observe_reader"));
  auto reader = reader_node->CreateReader<Chatter>(channel);
  ASSERT_NE(reader, nullptr);

  auto writer_node = CreateNode(UniqueName("observe_writer"));
  auto writer = writer_node->CreateWriter<Chatter>(channel);
  ASSERT_NE(writer, nullptr);

  ASSERT_TRUE(WaitFor([&]() { return reader->HasWriter(); },
                      std::chrono::seconds(2)));

  for (uint64_t seq = 1; seq <= 5; ++seq) {
    auto msg = std::make_shared<Chatter>();
    msg->set_seq(seq);
    msg->set_content("frame_" + std::to_string(seq));
    ASSERT_TRUE(writer->Write(msg));
  }

  ASSERT_TRUE(WaitFor(
      [&]() {
        reader->Observe();
        auto latest = reader->GetLatestObserved();
        return latest != nullptr && latest->seq() == 5U;
      },
      std::chrono::seconds(3)));
  auto latest = reader->GetLatestObserved();
  ASSERT_NE(latest, nullptr);
  EXPECT_EQ(latest->content(), "frame_5");
}

TEST(CoreAdRobustnessTest, DuplicateReaderOnSameNodeRejectedGracefully) {
  const std::string channel = UniqueName("dup_reader");
  auto node = CreateNode(UniqueName("dup_node"));
  std::atomic<int> received{0};
  auto first = node->CreateReader<Chatter>(
      channel, [&](const std::shared_ptr<Chatter>&) { received.fetch_add(1); });
  ASSERT_NE(first, nullptr);

  auto second = node->CreateReader<Chatter>(
      channel, [&](const std::shared_ptr<Chatter>&) {});
  EXPECT_EQ(second, nullptr);

  auto writer_node = CreateNode(UniqueName("dup_writer"));
  auto writer = writer_node->CreateWriter<Chatter>(channel);
  ASSERT_NE(writer, nullptr);
  ASSERT_TRUE(WaitFor([&]() { return first->HasWriter(); },
                      std::chrono::seconds(2)));

  auto msg = std::make_shared<Chatter>();
  msg->set_seq(1);
  ASSERT_TRUE(writer->Write(msg));
  EXPECT_TRUE(WaitFor([&]() { return received.load() >= 1; },
                      std::chrono::seconds(2)));
}

TEST(CoreAdRobustnessTest, ServiceClientTimesOutAndRecoversAcrossRestart) {
  const std::string service_name = UniqueName("rpc_recover");
  auto client_node = CreateNode(UniqueName("rpc_client"));
  auto client = client_node->CreateClient<Driver, Driver>(service_name);
  ASSERT_NE(client, nullptr);

  auto req = std::make_shared<Driver>();
  req->set_msg_id(10);
  req->set_content("ping");

  // No server yet: must fail promptly within bounded sub-second timeout.
  const auto t0 = std::chrono::steady_clock::now();
  EXPECT_EQ(client->SendRequest(req, std::chrono::milliseconds(150)), nullptr);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0);
  EXPECT_LT(elapsed.count(), 1000);

  auto start_server = [&](const std::string& tag) {
    auto node = CreateNode(UniqueName("rpc_server_" + tag));
    auto server = node->CreateService<Driver, Driver>(
        service_name, [tag](const std::shared_ptr<Driver>& request,
                            std::shared_ptr<Driver>& response) {
          response->set_msg_id(request->msg_id() + 1);
          response->set_content(tag + ":" + request->content());
        });
    return std::make_pair(std::move(node), std::move(server));
  };

  {
    auto [srv_node, srv] = start_server("v1");
    ASSERT_NE(srv, nullptr);
    std::shared_ptr<Driver> resp;
    ASSERT_TRUE(WaitFor(
        [&]() {
          resp = client->SendRequest(req, std::chrono::milliseconds(200));
          return resp != nullptr;
        },
        std::chrono::seconds(3)));
    EXPECT_EQ(resp->content(), "v1:ping");
    EXPECT_EQ(resp->msg_id(), 11U);
  }

  // After server teardown, client must not hang and must eventually fail.
  EXPECT_TRUE(WaitFor(
      [&]() {
        return client->SendRequest(req, std::chrono::milliseconds(150)) ==
               nullptr;
      },
      std::chrono::seconds(3)));

  // Replacement server must allow automatic recovery on the same client.
  {
    auto [srv_node, srv] = start_server("v2");
    ASSERT_NE(srv, nullptr);
    std::shared_ptr<Driver> resp;
    ASSERT_TRUE(WaitFor(
        [&]() {
          resp = client->SendRequest(req, std::chrono::milliseconds(200));
          return resp != nullptr && resp->content() == "v2:ping";
        },
        std::chrono::seconds(3)));
    EXPECT_EQ(resp->msg_id(), 11U);
  }
}

TEST(CoreAdRobustnessTest, ConcurrentEndpointCreateWriteDestroyStress) {
  constexpr int kThreads = 4;
  constexpr int kRounds = 15;
  const std::string shared_channel = UniqueName("churn_shared");
  std::atomic<int> write_errors{0};

  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([&, t]() {
      for (int r = 0; r < kRounds; ++r) {
        const std::string ch =
            (r % 2 == 0) ? shared_channel
                         : UniqueName("churn_priv_" + std::to_string(t));
        auto node = CreateNode(
            UniqueName("churn_node_" + std::to_string(t)));
        auto reader = node->CreateReader<Chatter>(
            ch, [](const std::shared_ptr<Chatter>&) {});
        auto writer = node->CreateWriter<Chatter>(ch);
        if (reader == nullptr || writer == nullptr) {
          write_errors.fetch_add(1);
          continue;
        }
        auto msg = std::make_shared<Chatter>();
        msg->set_seq(static_cast<uint64_t>(t * 1000 + r));
        msg->set_content("churn");
        if (!writer->Write(msg)) {
          write_errors.fetch_add(1);
        }
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }
  EXPECT_EQ(write_errors.load(), 0);
}

TEST(CoreAdRobustnessTest, SlowReaderDoesNotBlockFastReaderOnSameChannel) {
  constexpr uint64_t kFrames = 20;
  const std::string channel = UniqueName("slow_isolation");

  std::mutex gate_mutex;
  std::condition_variable gate_cv;
  bool slow_entered = false;
  bool release_slow = false;
  std::atomic<int> slow_calls{0};

  std::mutex fast_mutex;
  std::condition_variable fast_cv;
  bool fast_warmup = false;
  std::size_t fast_frames = 0;

  auto slow_node = CreateNode(UniqueName("iso_slow"));
  auto slow_reader = slow_node->CreateReader<Chatter>(
      MakeReaderConfig(channel, 4),
      [&](const std::shared_ptr<Chatter>& msg) {
        if (msg->seq() == kWarmupSeqBase) {
          return;
        }
        if (slow_calls.fetch_add(1) == 0) {
          std::unique_lock<std::mutex> lock(gate_mutex);
          slow_entered = true;
          gate_cv.notify_all();
          gate_cv.wait_for(lock, std::chrono::seconds(3),
                           [&]() { return release_slow; });
        }
      });

  auto fast_node = CreateNode(UniqueName("iso_fast"));
  auto fast_reader = fast_node->CreateReader<Chatter>(
      MakeReaderConfig(channel, kFrames * 2),
      [&](const std::shared_ptr<Chatter>& msg) {
        std::lock_guard<std::mutex> lock(fast_mutex);
        if (msg->seq() == kWarmupSeqBase) {
          fast_warmup = true;
          return;
        }
        ++fast_frames;
        if (fast_frames == kFrames) {
          fast_cv.notify_all();
        }
      });

  auto writer_node = CreateNode(UniqueName("iso_writer"));
  auto writer = writer_node->CreateWriter<Chatter>(channel);
  ASSERT_NE(slow_reader, nullptr);
  ASSERT_NE(fast_reader, nullptr);
  ASSERT_NE(writer, nullptr);

  // Warm up discovery before blocking the slow reader.
  ASSERT_TRUE(WaitFor(
      [&]() {
        auto warmup = std::make_shared<Chatter>();
        warmup->set_seq(kWarmupSeqBase);
        (void)writer->Write(warmup);
        std::lock_guard<std::mutex> lock(fast_mutex);
        return fast_warmup && slow_reader->HasWriter();
      },
      std::chrono::seconds(3)));

  auto first = std::make_shared<Chatter>();
  first->set_seq(0);
  ASSERT_TRUE(writer->Write(first));
  {
    std::unique_lock<std::mutex> lock(gate_mutex);
    ASSERT_TRUE(gate_cv.wait_for(lock, std::chrono::seconds(3),
                                 [&]() { return slow_entered; }));
  }

  for (uint64_t seq = 1; seq < kFrames; ++seq) {
    auto msg = std::make_shared<Chatter>();
    msg->set_seq(seq);
    ASSERT_TRUE(writer->Write(msg));
  }

  {
    std::unique_lock<std::mutex> lock(fast_mutex);
    EXPECT_TRUE(fast_cv.wait_for(lock, std::chrono::seconds(3),
                                 [&]() { return fast_frames == kFrames; }));
  }

  {
    std::lock_guard<std::mutex> lock(gate_mutex);
    release_slow = true;
  }
  gate_cv.notify_all();
}

TEST(CoreAdRobustnessTest, NodePodWriteAndMetricsTrackActivity) {
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  const std::string channel = UniqueName("/node_pod_metrics");

  std::mutex mutex;
  bool received = false;
  uint64_t received_frame = 0;

  auto reader_node = CreateNode(UniqueName("pod_metrics_r"));
  auto reader = reader_node->CreateReader<PodMessage>(
      channel, [&](const std::shared_ptr<PodMessage>& msg) {
        const auto view = msg->View();
        std::lock_guard<std::mutex> lock(mutex);
        received_frame = view.header.frame_id;
        received = true;
      });
  auto writer_node = CreateNode(UniqueName("pod_metrics_w"));
  auto writer = writer_node->CreateWriter<PodMessage>(channel);
  ASSERT_NE(reader, nullptr);
  ASSERT_NE(writer, nullptr);

  constexpr std::size_t kBytes = 4096;
  std::vector<uint8_t> payload(kBytes, 0xAB);
  const PodChunkHeader header = transport::MakeImagePodChunkHeader(
      123456, 77, 64, 64, 64, 1, static_cast<uint32_t>(kBytes));
  auto msg = std::make_shared<PodMessage>(header, payload.data(), kBytes);

  ASSERT_TRUE(WaitFor([&]() { return reader->HasWriter(); },
                      std::chrono::seconds(2)));
  ASSERT_TRUE(writer->Write(msg));
  ASSERT_TRUE(WaitFor(
      [&]() {
        std::lock_guard<std::mutex> lock(mutex);
        return received;
      },
      std::chrono::seconds(3)));
  EXPECT_EQ(received_frame, 77U);

  const auto snapshot = metrics::Registry::Instance().Snapshot();
  bool saw_writer = false;
  bool saw_consumer = false;
  for (const auto& ep : snapshot.endpoints) {
    if (ep.channel == channel) {
      if (ep.kind == metrics::Kind::Writer) saw_writer = true;
      if (ep.kind == metrics::Kind::Consumer) saw_consumer = true;
    }
  }
  EXPECT_TRUE(saw_writer);
  EXPECT_TRUE(saw_consumer);
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

TEST(CoreAdRobustnessTest, ConcurrentCreateServiceAndClientOnSameNode) {
  auto node = CreateNode(UniqueName("shared_rpc_node"));
  constexpr int kThreads = 4;
  constexpr int kPerThread = 4;
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([&, t]() {
      for (int i = 0; i < kPerThread; ++i) {
        const std::string name =
            UniqueName("concurrent_srv_" + std::to_string(t));
        auto srv = node->CreateService<Driver, Driver>(
            name, [](const std::shared_ptr<Driver>& req,
                     std::shared_ptr<Driver>& resp) {
              resp->set_msg_id(req->msg_id() + 1);
            });
        auto clt = node->CreateClient<Driver, Driver>(name);
        if (srv == nullptr || clt == nullptr) {
          failures.fetch_add(1);
        }
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }
  EXPECT_EQ(failures.load(), 0);
}

}  // namespace
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  if (const char* test_tmpdir = std::getenv("TEST_TMPDIR")) {
    const auto lock_path =
        (std::filesystem::path(test_tmpdir) / "iceoryx_roudi.lock").string();
    std::ofstream lock_file(lock_path);
    if (!lock_file) {
      std::cerr << "failed to create iceoryx lock fixture: " << lock_path
                << '\n';
      return EXIT_FAILURE;
    }
    lock_file.close();
    std::filesystem::permissions(
        lock_path, std::filesystem::perms::owner_read |
                       std::filesystem::perms::group_read |
                       std::filesystem::perms::others_read);
    setenv("CYBER_ICEORYX_ROUDI_LOCK", lock_path.c_str(), 1);
  }
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int result = RUN_ALL_TESTS();
  apollo::cyber::Clear();
  return result;
}
