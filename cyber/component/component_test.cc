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

#include "cyber/component/component.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>

#include "gtest/gtest.h"

#include "cyber/init.h"
#include "cyber/message/raw_message.h"
#include "cyber/metrics/metrics.h"

DEFINE_string(component_resource_test_flag, "default",
              "Flag used by component resource tests.");

namespace apollo {
namespace cyber {

using apollo::cyber::Component;
using apollo::cyber::message::RawMessage;
using apollo::cyber::proto::ComponentConfig;
using apollo::cyber::proto::TimerComponentConfig;
static bool ret_proc = true;
static bool ret_init = true;
template <typename M0, typename M1 = NullType, typename M2 = NullType,
          typename M3 = NullType>
class Component_A : public Component<M0, M1, M2, M3> {
 public:
  Component_A() {}
  bool Init() { return ret_init; }

 private:
  bool Proc(const std::shared_ptr<M0>& msg0, const std::shared_ptr<M1>& msg1,
            const std::shared_ptr<M2>& msg2, const std::shared_ptr<M3>& msg3) {
    return ret_proc;
  }
};

template <typename M0, typename M1>
class Component_B : public Component<M0, M1> {
 public:
  Component_B() {}
  bool Init() { return ret_init; }

 private:
  bool Proc(const std::shared_ptr<M0>&, const std::shared_ptr<M1>&) {
    return ret_proc;
  }
};

template <typename M0>
class Component_C : public Component<M0> {
 public:
  Component_C() {}
  bool Init() { return ret_init; }

 private:
  bool Proc(const std::shared_ptr<M0>&) { return ret_proc; }
};

class ResourceTestComponent : public ComponentBase {
 public:
  using ComponentBase::LoadConfigFiles;
  using ComponentBase::ResolveComponentConfigPath;
  bool Init() override { return true; }
};

TEST(CommonComponent, LoadsComponentFlagFile) {
  namespace fs = std::filesystem;
  const char* test_tmpdir = std::getenv("TEST_TMPDIR");
  ASSERT_NE(test_tmpdir, nullptr);
  const fs::path root = fs::path(test_tmpdir) / "component_flag_runtime";
  fs::create_directories(root / "conf");
  std::ofstream(root / "conf/example.flags")
      << "--component_resource_test_flag=loaded\n";

  const char* old_root = std::getenv("WHEELOS_RUNTIME_ROOT");
  const bool had_root = old_root != nullptr;
  const std::string saved_root = had_root ? old_root : "";
  google::FlagSaver saved_flags;
  setenv("WHEELOS_RUNTIME_ROOT", root.c_str(), 1);
  ResourceTestComponent component;
  EXPECT_TRUE(component.LoadConfigFiles("", "conf/example.flags"));
  EXPECT_EQ(FLAGS_component_resource_test_flag, "loaded");
  if (had_root) {
    setenv("WHEELOS_RUNTIME_ROOT", saved_root.c_str(), 1);
  } else {
    unsetenv("WHEELOS_RUNTIME_ROOT");
  }
}

TEST(CommonComponent, DotRelativeAssetRemainsConfinedToAssets) {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "component_resource_test";
  fs::create_directories(root / "assets");
  fs::create_directories(root / "conf");
  std::ofstream(root / "conf/example") << "test";
  fs::create_symlink(root / "conf/example", root / "assets/escape");
  const char* old_root = std::getenv("WHEELOS_RUNTIME_ROOT");
  const bool had_root = old_root != nullptr;
  const std::string saved_root = had_root ? old_root : "";
  setenv("WHEELOS_RUNTIME_ROOT", root.c_str(), 1);
  ResourceTestComponent component;
  std::string resolved;
  EXPECT_TRUE(
      component.ResolveComponentConfigPath("./conf/example", &resolved));
  EXPECT_EQ(fs::canonical(root / "conf/example").string(), resolved);
  EXPECT_FALSE(
      component.ResolveComponentConfigPath("./assets/escape", &resolved));
  if (had_root) {
    setenv("WHEELOS_RUNTIME_ROOT", saved_root.c_str(), 1);
  } else {
    unsetenv("WHEELOS_RUNTIME_ROOT");
  }
  fs::remove_all(root);
}

TEST(CommonComponent, init) {
  ret_proc = true;
  ret_init = true;
  apollo::cyber::proto::ComponentConfig compcfg;
  auto msg_str1 = std::make_shared<message::RawMessage>();
  auto msg_str2 = std::make_shared<message::RawMessage>();
  auto msg_str3 = std::make_shared<message::RawMessage>();
  auto msg_str4 = std::make_shared<message::RawMessage>();

  compcfg.set_name("perception");
  apollo::cyber::proto::ReaderOption* read_opt = compcfg.add_readers();
  read_opt->set_channel("/perception/channel");
  auto comC = std::make_shared<Component_C<RawMessage>>();
  EXPECT_TRUE(comC->Initialize(compcfg));
  EXPECT_TRUE(comC->Process(msg_str1));

  compcfg.set_name("perception2");
  apollo::cyber::proto::ReaderOption* read_opt2 = compcfg.add_readers();
  read_opt2->set_channel("/driver/channel1");
  auto comB = std::make_shared<Component_B<RawMessage, RawMessage>>();
  EXPECT_TRUE(comB->Initialize(compcfg));
  EXPECT_TRUE(comB->Process(msg_str1, msg_str2));

  compcfg.set_name("perception3");
  apollo::cyber::proto::ReaderOption* read_opt3 = compcfg.add_readers();
  read_opt3->set_channel("/driver/channel2");
  compcfg.set_name("perception4");
  apollo::cyber::proto::ReaderOption* read_opt4 = compcfg.add_readers();
  read_opt4->set_channel("/driver/channel3");
  auto comA = std::make_shared<
      Component_A<RawMessage, RawMessage, RawMessage, RawMessage>>();
  EXPECT_TRUE(comA->Initialize(compcfg));
  EXPECT_TRUE(comA->Process(msg_str1, msg_str2, msg_str3, msg_str4));
}

TEST(CommonComponentFail, init) {
  ret_proc = false;
  ret_init = false;
  apollo::cyber::proto::ComponentConfig compcfg;

  auto msg_str1 = std::make_shared<message::RawMessage>();
  auto msg_str2 = std::make_shared<message::RawMessage>();
  auto msg_str3 = std::make_shared<message::RawMessage>();
  auto msg_str4 = std::make_shared<message::RawMessage>();

  compcfg.set_name("perception_f");
  apollo::cyber::proto::ReaderOption* read_opt = compcfg.add_readers();
  read_opt->set_channel("/perception/channel");
  auto comC = std::make_shared<Component_C<RawMessage>>();
  EXPECT_FALSE(comC->Initialize(compcfg));
  EXPECT_FALSE(comC->Process(msg_str1));

  compcfg.set_name("perception2_f");
  apollo::cyber::proto::ReaderOption* read_opt2 = compcfg.add_readers();
  read_opt2->set_channel("/driver/channel1");
  auto comB = std::make_shared<Component_B<RawMessage, RawMessage>>();
  EXPECT_FALSE(comB->Initialize(compcfg));
  EXPECT_FALSE(comB->Process(msg_str1, msg_str2));

  compcfg.set_name("perception3_f");
  apollo::cyber::proto::ReaderOption* read_opt3 = compcfg.add_readers();
  read_opt3->set_channel("/driver/channel2");
  apollo::cyber::proto::ReaderOption* read_opt4 = compcfg.add_readers();
  read_opt4->set_channel("/driver/channel3");
  auto comA = std::make_shared<
      Component_A<RawMessage, RawMessage, RawMessage, RawMessage>>();
  EXPECT_FALSE(comA->Initialize(compcfg));
  EXPECT_FALSE(comA->Process(msg_str1, msg_str2, msg_str3, msg_str4));
}

TEST(CommonComponent, ProcessFailureIsCountedOnce) {
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  ret_init = true;
  ret_proc = false;
  ComponentConfig config;
  config.set_name("metrics_component_process_failure");
  config.add_readers()->set_channel("/metrics/component/process");
  auto component = std::make_shared<Component_C<RawMessage>>();
  ASSERT_TRUE(component->Initialize(config));
  auto message = std::make_shared<RawMessage>("test");
  EXPECT_FALSE(component->Process(message));
  ret_proc = true;
  EXPECT_TRUE(component->Process(message));

  bool found = false;
  for (const auto& endpoint :
       metrics::Registry::Instance().Snapshot().endpoints) {
    if (endpoint.consumer == config.name() + ":component") {
      found = true;
      EXPECT_EQ(endpoint.callback_count, 2);
      EXPECT_EQ(endpoint.callback_completed_count, 2);
      EXPECT_EQ(endpoint.callback_error_count, 1);
      EXPECT_EQ(endpoint.callback_latency.count, 2);
    }
  }
  EXPECT_TRUE(found);
  component->Shutdown();
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

TEST(CommonComponent, HealthTransitionsExportToMetrics) {
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  ret_init = true;
  ret_proc = true;
  ComponentConfig config;
  config.set_name("health_state_component");
  config.add_readers()->set_channel("/health/component/test");
  auto component = std::make_shared<Component_C<RawMessage>>();
  EXPECT_EQ(component->Health(), ComponentBase::ComponentHealth::kInitializing);
  ASSERT_TRUE(component->Initialize(config));
  EXPECT_EQ(component->Health(), ComponentBase::ComponentHealth::kActive);

  component->SetHealth(ComponentBase::ComponentHealth::kDegraded, 7);
  EXPECT_EQ(component->Health(), ComponentBase::ComponentHealth::kDegraded);
  EXPECT_EQ(component->HealthCode(), 7U);

  bool found = false;
  for (const auto& endpoint :
       metrics::Registry::Instance().Snapshot().endpoints) {
    if (endpoint.consumer == config.name() + ":component") {
      found = true;
      EXPECT_EQ(endpoint.health, metrics::ComponentHealth::kDegraded);
      EXPECT_EQ(endpoint.health_code, 7U);
    }
  }
  EXPECT_TRUE(found);
  component->Shutdown();
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

class DegradedInitComponent : public Component<RawMessage> {
 public:
  bool Init() override {
    SetHealth(ComponentHealth::kDegraded, 99);
    return true;
  }

 private:
  bool Proc(const std::shared_ptr<RawMessage>&) override { return true; }
};

TEST(CommonComponent, PreservesHealthSetDuringInit) {
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  ComponentConfig config;
  config.set_name("degraded_init_component");
  config.add_readers()->set_channel("/health/component/degraded_init");
  auto component = std::make_shared<DegradedInitComponent>();
  ASSERT_TRUE(component->Initialize(config));
  EXPECT_EQ(component->Health(), ComponentBase::ComponentHealth::kDegraded);
  EXPECT_EQ(component->HealthCode(), 99U);

  bool found = false;
  for (const auto& endpoint :
       metrics::Registry::Instance().Snapshot().endpoints) {
    if (endpoint.consumer == config.name() + ":component") {
      found = true;
      EXPECT_EQ(endpoint.health, metrics::ComponentHealth::kDegraded);
      EXPECT_EQ(endpoint.health_code, 99U);
    }
  }
  EXPECT_TRUE(found);
  component->Shutdown();
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  return RUN_ALL_TESTS();
}
