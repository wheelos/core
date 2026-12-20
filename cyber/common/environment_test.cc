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

#include "cyber/common/environment.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "gtest/gtest.h"

namespace apollo {
namespace cyber {
namespace common {

TEST(EnvironmentTest, get_env) {
  unsetenv("EnvironmentTest_get_env");
  std::string env_value = GetEnv("EnvironmentTest_get_env");
  EXPECT_EQ(env_value, "");
  setenv("EnvironmentTest_get_env", "123456789", 1);
  env_value = GetEnv("EnvironmentTest_get_env");
  EXPECT_EQ(env_value, "123456789");
  unsetenv("EnvironmentTest_get_env");

  const std::string default_value = "DEFAULT_FOR_TEST";
  EXPECT_EQ(default_value, GetEnv("SOMETHING_NOT_EXIST", default_value));
}

TEST(EnvironmentTest, work_root) {
  const char* original = std::getenv("WHEELOS_RUNTIME_ROOT");
  const bool was_set = original != nullptr;
  const std::string value = was_set ? original : "";
  setenv("WHEELOS_RUNTIME_ROOT", "/tmp/runtime-root", 1);
  setenv("CYBER_PATH", "/tmp/legacy-root", 1);
  EXPECT_EQ(WorkRoot(), "/tmp/runtime-root");
  if (was_set) {
    setenv("WHEELOS_RUNTIME_ROOT", value.c_str(), 1);
  } else {
    unsetenv("WHEELOS_RUNTIME_ROOT");
  }
  unsetenv("CYBER_PATH");
}

TEST(EnvironmentTest, resolve_runfiles_skips_missing_workspaces) {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "environment_test_runfiles";
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root / "_main");
  fs::create_directories(root / "wheelos_core+" / "cyber" / "conf");
  {
    std::ofstream conf(root / "wheelos_core+" / "cyber" / "conf" /
                       "cyber.pb.conf");
    conf << "# runfiles test\n";
  }

  const char* old_runfiles = std::getenv("RUNFILES_DIR");
  const char* old_srcdir = std::getenv("TEST_SRCDIR");
  const char* old_workspace = std::getenv("TEST_WORKSPACE");
  const std::string saved_runfiles = old_runfiles ? old_runfiles : "";
  const std::string saved_srcdir = old_srcdir ? old_srcdir : "";
  const std::string saved_workspace = old_workspace ? old_workspace : "";

  setenv("RUNFILES_DIR", root.c_str(), 1);
  unsetenv("TEST_SRCDIR");
  setenv("TEST_WORKSPACE", "_main", 1);

  std::string resolved;
  EXPECT_TRUE(ResolveRunfilesFile(fs::path("cyber") / "conf" / "cyber.pb.conf",
                                  &resolved));
  EXPECT_EQ(fs::path(resolved), fs::canonical(root / "wheelos_core+" / "cyber" /
                                              "conf" / "cyber.pb.conf"));

  const char* old_runtime_root = std::getenv("WHEELOS_RUNTIME_ROOT");
  const std::string saved_runtime_root =
      old_runtime_root ? old_runtime_root : "";
  unsetenv("WHEELOS_RUNTIME_ROOT");
  EXPECT_EQ(fs::path(WorkRoot()),
            fs::canonical(root / "wheelos_core+" / "cyber"));
  if (old_runtime_root) {
    setenv("WHEELOS_RUNTIME_ROOT", saved_runtime_root.c_str(), 1);
  } else {
    unsetenv("WHEELOS_RUNTIME_ROOT");
  }

  if (old_runfiles) {
    setenv("RUNFILES_DIR", saved_runfiles.c_str(), 1);
  } else {
    unsetenv("RUNFILES_DIR");
  }
  if (old_srcdir) {
    setenv("TEST_SRCDIR", saved_srcdir.c_str(), 1);
  } else {
    unsetenv("TEST_SRCDIR");
  }
  if (old_workspace) {
    setenv("TEST_WORKSPACE", saved_workspace.c_str(), 1);
  } else {
    unsetenv("TEST_WORKSPACE");
  }
  fs::remove_all(root, ec);
}

}  // namespace common
}  // namespace cyber
}  // namespace apollo
