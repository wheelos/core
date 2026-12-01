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

#include "cyber/common/global_data.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "gtest/gtest.h"

namespace apollo {
namespace cyber {
namespace common {

namespace fs = std::filesystem;

TEST(GlobalDataTest, RequiresRuntimeRootOutsideBazelTest) {
  EXPECT_DEATH(
      {
        unsetenv("WHEELOS_RUNTIME_ROOT");
        unsetenv("WHEELOS_CONFIG_ROOT");
        unsetenv("TEST_SRCDIR");
        unsetenv("RUNFILES_DIR");
        unsetenv("RUNFILES_MANIFEST_FILE");
        setenv("CYBER_PATH", "/tmp", 1);
        setenv("APOLLO_ROOT_DIR", "/tmp", 1);
        GlobalData::Instance();
      },
      "WHEELOS_RUNTIME_ROOT is required");
}

TEST(GlobalDataTest, FallsBackToRunfilesUnderBazelTest) {
  EXPECT_EXIT(
      {
        unsetenv("WHEELOS_RUNTIME_ROOT");
        unsetenv("WHEELOS_CONFIG_ROOT");
        setenv("CYBER_PATH", "/nonexistent/legacy_cyber", 1);
        setenv("APOLLO_ROOT_DIR", "/nonexistent/legacy_apollo", 1);
        if (!GlobalData::Instance()->Config().has_run_mode_conf()) {
          std::exit(2);
        }
        std::exit(0);
      },
      ::testing::ExitedWithCode(0), "");
}

TEST(GlobalDataTest, UsesExplicitRuntimeRootConfig) {
  const auto* test_info =
      ::testing::UnitTest::GetInstance()->current_test_info();
  const fs::path root =
      fs::temp_directory_path() / "global_data_test" / test_info->name();
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root / "conf");
  {
    std::ofstream conf(root / "conf/cyber.pb.conf");
    conf << "run_mode_conf {\n"
            "  run_mode: MODE_SIMULATION\n"
            "  clock_mode: MODE_MOCK\n"
            "}\n";
  }

  EXPECT_EXIT(
      {
        unsetenv("WHEELOS_CONFIG_ROOT");
        unsetenv("TEST_SRCDIR");
        setenv("WHEELOS_RUNTIME_ROOT", root.c_str(), 1);
        auto* data = GlobalData::Instance();
        if (data->IsRealityMode() || !data->IsMockTimeMode()) {
          std::exit(2);
        }
        std::exit(0);
      },
      ::testing::ExitedWithCode(0), "");

  fs::remove_all(root, ec);
}

}  // namespace common
}  // namespace cyber
}  // namespace apollo
