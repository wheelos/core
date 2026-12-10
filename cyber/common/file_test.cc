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

//  Created Date: 2025-10-25
//  Author: daohu527 <daohu527@gmail.com>

#include "cyber/common/file.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cyber/proto/unit_test.pb.h"

#include "cyber/common/resource_manager.h"

namespace apollo {
namespace cyber {
namespace common {

namespace fs = std::filesystem;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::UnorderedElementsAre;

class FileTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // Create unique, isolated sandbox directories for each test
    const auto* test_info =
        ::testing::UnitTest::GetInstance()->current_test_info();
    test_root_ =
        fs::temp_directory_path() / "file_test_root" / test_info->name();
    fs::remove_all(test_root_);
    fs::create_directories(test_root_);
    SaveEnvironmentVariable("WHEELOS_RUNTIME_ROOT",
                            &original_runtime_root_is_set_,
                            &original_runtime_root_);
    unsetenv("WHEELOS_RUNTIME_ROOT");
  }

  void TearDown() override {
    std::error_code ec;
    fs::remove_all(test_root_, ec);
    RestoreEnvironmentVariable("WHEELOS_RUNTIME_ROOT",
                               original_runtime_root_is_set_,
                               original_runtime_root_);
    ASSERT_FALSE(ec) << "TearDown failed to clean up: " << test_root_.string();
  }

  // Helper to get full path within the test sandbox
  fs::path GetTestPath(const std::string& relative_path) const {
    return test_root_ / relative_path;
  }

  static void SaveEnvironmentVariable(const char* name, bool* was_set,
                                      std::string* value) {
    const char* original = std::getenv(name);
    *was_set = original != nullptr;
    *value = original == nullptr ? "" : original;
  }

  static void RestoreEnvironmentVariable(const char* name, bool was_set,
                                         const std::string& value) {
    if (was_set) {
      setenv(name, value.c_str(), 1);
    } else {
      unsetenv(name);
    }
  }

  fs::path test_root_;
  bool original_runtime_root_is_set_ = false;
  std::string original_runtime_root_;
};

TEST_F(FileTest, ProtoIOCombined) {
  proto::UnitTest message;
  message.set_class_name("ProtoTest");
  const auto ascii_path = GetTestPath("message.ascii");
  const auto bin_path = GetTestPath("message.bin");
  const auto json_path = GetTestPath("message.json");

  // Testing ASCII reading and writing
  ASSERT_TRUE(SetProtoToASCIIFile(message, ascii_path.string()));
  proto::UnitTest read_ascii;
  ASSERT_TRUE(GetProtoFromASCIIFile(ascii_path.string(), &read_ascii));
  EXPECT_EQ(read_ascii.class_name(), "ProtoTest");

  // Testing Binary reading and writing
  ASSERT_TRUE(SetProtoToBinaryFile(message, bin_path.string()));
  proto::UnitTest read_bin;
  ASSERT_TRUE(GetProtoFromBinaryFile(bin_path.string(), &read_bin));
  EXPECT_EQ(read_bin.class_name(), "ProtoTest");

  // Testing JSON reading and writing
  {
    std::ofstream ofs(json_path);
    ofs << R"({"className": "JsonTest"})";
  }
  proto::UnitTest read_json;
  ASSERT_TRUE(GetProtoFromJsonFile(json_path.string(), &read_json));
  EXPECT_EQ(read_json.class_name(), "JsonTest");

  // Testing malformed JSON handling
  {
    std::ofstream ofs(json_path);
    ofs << R"({"className": )";
  }
  EXPECT_FALSE(GetProtoFromJsonFile(json_path.string(), &read_json));
}

TEST_F(FileTest, ResolveExplicitConfigOutsideRuntime) {
  const fs::path external = GetTestPath("external.pb.txt");
  std::ofstream(external) << "external";
  std::string selected;
  ASSERT_TRUE(ResourceManager::ResolveConfigPath(external.string(), &selected));
  EXPECT_EQ(fs::canonical(external).string(), selected);
  EXPECT_FALSE(
      ResourceManager::ResolveConfigPath("../external.pb.txt", &selected));
}

TEST_F(FileTest, DotRelativeConfigUsesRuntimeNotWorkingDirectory) {
  const fs::path runtime = GetTestPath("runtime");
  const fs::path cwd = GetTestPath("cwd");
  fs::create_directories(runtime / "conf");
  fs::create_directories(cwd / "conf");
  std::ofstream(runtime / "conf/example") << "runtime";
  std::ofstream(cwd / "conf/example") << "cwd";
  setenv("WHEELOS_RUNTIME_ROOT", runtime.c_str(), 1);
  const fs::path old_cwd = fs::current_path();
  struct RestoreCwd {
    fs::path path;
    ~RestoreCwd() { fs::current_path(path); }
  } restore{old_cwd};
  fs::current_path(cwd);
  std::string selected;
  ASSERT_TRUE(ResourceManager::ResolveConfigPath("./conf/example", &selected));
  EXPECT_EQ(fs::canonical(runtime / "conf/example").string(), selected);
  EXPECT_FALSE(
      ResourceManager::ResolveConfigPath("../conf/example", &selected));
}

TEST_F(FileTest, ResolveAbsolutePathDirectly) {
  const fs::path software_root = GetTestPath("software");
  const fs::path default_path =
      software_root / "modules/canbus/conf/canbus_conf.pb.txt";
  fs::create_directories(default_path.parent_path());
  {
    std::ofstream default_file(default_path);
    default_file << "default";
  }

  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  ASSERT_TRUE(ResourceManager::ResolveConfigPath(default_path.string(),
                                                 &selected_path));
  EXPECT_EQ(fs::canonical(default_path).string(), selected_path);
}

TEST_F(FileTest, ResolveConfigPathThroughSoftwareRootAlias) {
  const fs::path software_root = GetTestPath("software");
  const fs::path config_key = "cyber/conf/cyber.pb.conf";
  const fs::path default_path = software_root / config_key;
  const fs::path software_alias = GetTestPath("runfiles");
  const fs::path outside_root = GetTestPath("outside");
  const fs::path outside_alias = GetTestPath("outside_runfiles");
  fs::create_directories(default_path.parent_path());
  fs::create_directories((outside_root / config_key).parent_path());
  {
    std::ofstream default_file(default_path);
    default_file << "default";
    std::ofstream outside_file(outside_root / config_key);
    outside_file << "outside";
  }
  fs::create_directory_symlink(software_root, software_alias);
  fs::create_directory_symlink(outside_root, outside_alias);
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  ASSERT_TRUE(ResourceManager::ResolveConfigPath(
      (software_alias / config_key).string(), &selected_path));
  EXPECT_EQ(fs::canonical(default_path).string(), selected_path);
  EXPECT_TRUE(ResourceManager::ResolveConfigPath(
      (outside_alias / config_key).string(), &selected_path));
  EXPECT_EQ(fs::canonical(outside_root / config_key).string(), selected_path);
}

TEST_F(FileTest, ResolveConfigPathRejectsInvalidRootAndTraversal) {
  const fs::path software_root = GetTestPath("software");
  const fs::path default_path =
      software_root / "modules/canbus/conf/canbus_conf.pb.txt";
  const fs::path traversal_target = software_root / "outside.conf";
  fs::create_directories(default_path.parent_path());
  {
    std::ofstream default_file(default_path);
    default_file << "default";
    std::ofstream outside_file(traversal_target);
    outside_file << "outside";
  }
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  setenv("WHEELOS_RUNTIME_ROOT", GetTestPath("missing-root").c_str(), 1);
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      "modules/canbus/conf/canbus_conf.pb.txt", &selected_path));

  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);
  EXPECT_FALSE(ResourceManager::ResolveConfigPath("modules/../outside.conf",
                                                  &selected_path));
  EXPECT_TRUE(ResourceManager::ResolveConfigPath(
      (software_root / "modules/../outside.conf").string(), &selected_path));
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      (GetTestPath("outside.conf")).string(), &selected_path));
}

TEST_F(FileTest, ResolveConfigPathFailsWhenFileIsMissing) {
  const fs::path software_root = GetTestPath("software");
  fs::create_directories(software_root);
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      (software_root / "modules/canbus/conf/missing.pb.txt").string(),
      &selected_path));
}

TEST_F(FileTest, ResolveConfigPathRejectsBrokenSymlink) {
  const fs::path software_root = GetTestPath("software");
  const fs::path default_path =
      software_root / "modules/canbus/conf/canbus_conf.pb.txt";
  fs::create_directories(default_path.parent_path());
  fs::create_symlink(GetTestPath("missing.conf"), default_path);
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      "modules/canbus/conf/canbus_conf.pb.txt", &selected_path));
}

TEST_F(FileTest, ResolveConfigPathRejectsSymlinkEscape) {
  const fs::path software_root = GetTestPath("software");
  const fs::path default_path =
      software_root / "modules/canbus/conf/canbus_conf.pb.txt";
  const fs::path outside_path = GetTestPath("outside.conf");
  fs::create_directories(default_path.parent_path());
  {
    std::ofstream outside_file(outside_path);
    outside_file << "outside";
  }
  fs::create_symlink(outside_path, default_path);
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      "modules/canbus/conf/canbus_conf.pb.txt", &selected_path));
}

TEST_F(FileTest, ResolveRelativeConfigPathUsesRuntimeRoot) {
  const fs::path software_root = GetTestPath("software");
  const fs::path default_path =
      software_root / "modules/canbus/conf/canbus_conf.pb.txt";
  fs::create_directories(default_path.parent_path());
  {
    std::ofstream default_file(default_path);
    default_file << "default";
  }
  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  std::string selected_path;
  ASSERT_TRUE(ResourceManager::ResolveConfigPath(
      "modules/canbus/conf/canbus_conf.pb.txt", &selected_path));
  EXPECT_EQ((software_root / "modules/canbus/conf/canbus_conf.pb.txt")
                .lexically_normal()
                .string(),
            selected_path);
}

TEST_F(FileTest, ResolveConfigPathFailsWhenRuntimeIsMissing) {
  setenv("WHEELOS_RUNTIME_ROOT", GetTestPath("software").c_str(), 1);

  std::string selected_path;
  EXPECT_FALSE(ResourceManager::ResolveConfigPath(
      "modules/canbus/conf/missing.pb.txt", &selected_path));
}

TEST_F(FileTest, ResolveConfigDirectoryUsesRuntimeAndRejectsEscapes) {
  const fs::path root = GetTestPath("runtime");
  const fs::path directory = root / "conf/hmi/modes";
  const fs::path outside = GetTestPath("outside");
  fs::create_directories(directory);
  fs::create_directories(outside);
  std::ofstream(directory / "mode.pb.txt") << "mode";
  fs::create_directory_symlink(outside, root / "conf/hmi/escape");
  setenv("WHEELOS_RUNTIME_ROOT", root.c_str(), 1);

  std::string selected;
  ASSERT_TRUE(
      ResourceManager::ResolveConfigDirectory("conf/hmi/modes", &selected));
  EXPECT_EQ(fs::canonical(directory).string(), selected);
  EXPECT_TRUE(
      ResourceManager::ResolveConfigDirectory(outside.string(), &selected));
  EXPECT_FALSE(
      ResourceManager::ResolveConfigDirectory("conf/hmi/../modes", &selected));
  EXPECT_FALSE(
      ResourceManager::ResolveConfigDirectory("conf/hmi/escape", &selected));
  EXPECT_FALSE(
      ResourceManager::ResolveConfigDirectory("conf/hmi/missing", &selected));
  EXPECT_FALSE(ResourceManager::ResolveConfigDirectory(
      "conf/hmi/modes/mode.pb.txt", &selected));
  EXPECT_FALSE(ResourceManager::ResolveConfigPath("conf/hmi/modes", &selected));
}

TEST_F(FileTest, ResolveAssetPathUsesRuntimeAssets) {
  const fs::path asset_root = GetTestPath("installed/assets");
  const fs::path map_bundle = asset_root / "sites/map/borregas_ave";
  fs::create_directories(map_bundle);
  {
    std::ofstream map_file(map_bundle / "base_map.bin", std::ios::binary);
    map_file << "map";
  }
  setenv("WHEELOS_RUNTIME_ROOT", asset_root.parent_path().c_str(), 1);

  std::string resolved_path;
  ASSERT_TRUE(ResourceManager::ResolveAssetPath("sites/map/borregas_ave",
                                                &resolved_path));
  EXPECT_EQ(fs::canonical(map_bundle).string(), resolved_path);
}

TEST_F(FileTest, ResolveAssetPathAcceptsEmptyDirectory) {
  const fs::path asset_root = GetTestPath("installed/assets");
  const fs::path empty_bundle = asset_root / "runtime/models/empty";
  fs::create_directories(empty_bundle);
  setenv("WHEELOS_RUNTIME_ROOT", asset_root.parent_path().c_str(), 1);

  std::string resolved_path;
  ASSERT_TRUE(ResourceManager::ResolveAssetPath("runtime/models/empty",
                                                &resolved_path));
  EXPECT_EQ(fs::canonical(empty_bundle).string(), resolved_path);
}

TEST_F(FileTest, ResolveAssetPathRejectsMissingAndEscapingKeys) {
  const fs::path asset_root = GetTestPath("installed/assets");
  fs::create_directories(asset_root / "vehicles/cargo/calibration");
  setenv("WHEELOS_RUNTIME_ROOT", asset_root.parent_path().c_str(), 1);

  std::string resolved_path;
  EXPECT_FALSE(ResourceManager::ResolveAssetPath(".", &resolved_path));
  EXPECT_FALSE(ResourceManager::ResolveAssetPath("../outside", &resolved_path));
  EXPECT_FALSE(ResourceManager::ResolveAssetPath("runtime/models/missing",
                                                 &resolved_path));
  const fs::path outside = GetTestPath("outside");
  fs::create_directories(outside);
  fs::create_directory_symlink(outside, asset_root / "escape");
  EXPECT_FALSE(ResourceManager::ResolveAssetPath("escape", &resolved_path));
  fs::remove_all(asset_root);
  fs::create_directory_symlink(outside, asset_root);
  EXPECT_FALSE(ResourceManager::ResolveAssetPath("anything", &resolved_path));
}

TEST_F(FileTest, LoadConfigProtoAndLoadAssetProtoParseResolvedProtos) {
  const fs::path software_root = GetTestPath("software");
  const fs::path asset_root = software_root / "assets";
  const fs::path default_conf = software_root / "conf/planning/planning.pb.txt";
  const fs::path asset_proto =
      asset_root / "vehicles/cargo/calibration/extrinsics.pb.txt";

  fs::create_directories(default_conf.parent_path());
  fs::create_directories(asset_proto.parent_path());

  proto::UnitTest default_msg;
  default_msg.set_class_name("DefaultConfig");
  ASSERT_TRUE(SetProtoToASCIIFile(default_msg, default_conf.string()));

  proto::UnitTest asset_msg;
  asset_msg.set_class_name("AssetCalibration");
  ASSERT_TRUE(SetProtoToASCIIFile(asset_msg, asset_proto.string()));

  setenv("WHEELOS_RUNTIME_ROOT", software_root.c_str(), 1);

  proto::UnitTest loaded_config;
  ASSERT_TRUE(ResourceManager::LoadConfigProto("conf/planning/planning.pb.txt",
                                               &loaded_config));
  EXPECT_EQ("DefaultConfig", loaded_config.class_name());

  proto::UnitTest loaded_asset;
  ASSERT_TRUE(ResourceManager::LoadAssetProto(
      "vehicles/cargo/calibration/extrinsics.pb.txt", &loaded_asset));
  EXPECT_EQ("AssetCalibration", loaded_asset.class_name());
}

TEST_F(FileTest, ContentAndExistence) {
  const auto dir_path = GetTestPath("a_dir");
  const auto file_path = GetTestPath("a_file.txt");
  fs::create_directory(dir_path);
  const std::string content_to_write = "Hello, Cyber!";
  {
    std::ofstream ofs(file_path);
    ofs << content_to_write;
  }

  // Testing PathExists and DirectoryExists
  EXPECT_TRUE(PathExists(dir_path.string()));
  EXPECT_TRUE(PathExists(file_path.string()));
  EXPECT_FALSE(PathExists(GetTestPath("non_existent").string()));
  EXPECT_TRUE(DirectoryExists(dir_path.string()));
  EXPECT_FALSE(DirectoryExists(file_path.string()));

  // Testing GetContent
  std::string read_content;
  ASSERT_TRUE(GetContent(file_path.string(), &read_content));
  EXPECT_EQ(read_content, content_to_write);
  EXPECT_FALSE(GetContent("non_existent_file", &read_content));
}

TEST_F(FileTest, DirectoryModification) {
  // Testing CreateDirectory
  const auto single_dir = GetTestPath("single_dir");
  EXPECT_TRUE(CreateDirectory(single_dir.string()));
  EXPECT_TRUE(fs::is_directory(single_dir));
  EXPECT_TRUE(CreateDirectory(single_dir.string()));  // 幂等性

  // Testing CreateDirectories
  const auto nested_dir = GetTestPath("a/b/c");
  EXPECT_TRUE(CreateDirectories(nested_dir.string()));
  EXPECT_TRUE(fs::is_directory(nested_dir));

  const auto conflicting_file = GetTestPath("conflicting_file");
  { std::ofstream ofs(conflicting_file); }
  EXPECT_FALSE(CreateDirectory(conflicting_file.string()));
  EXPECT_FALSE(CreateDirectories(conflicting_file.string()));

  // Testing Remove
  EXPECT_FALSE(Remove(GetTestPath("a").string()));
  EXPECT_TRUE(fs::exists(GetTestPath("a")));

  EXPECT_TRUE(Remove(conflicting_file.string()));
  EXPECT_FALSE(fs::exists(conflicting_file));
}

TEST_F(FileTest, RemoveAll_Functionality) {
  const auto non_empty_dir = GetTestPath("non_empty_dir");
  fs::create_directories(non_empty_dir / "sub/folder");
  {
    std::ofstream ofs(non_empty_dir / "sub/file.txt");
    ofs << "data";
  }

  // Successfully deleted a non-empty directory
  EXPECT_TRUE(RemoveAll(non_empty_dir.string()));
  EXPECT_FALSE(fs::exists(non_empty_dir));

  // Idempotence: Deleting a non-existent directory also returns true
  EXPECT_TRUE(RemoveAll(non_empty_dir.string()));
}

TEST_F(FileTest, ClearDirectory) {
  const auto root_dir = GetTestPath("clear_directory");
  const auto nested_dir = root_dir / "nested";
  const auto file_path = root_dir / "file.txt";
  const auto nested_file_path = nested_dir / "nested.txt";
  fs::create_directories(nested_dir);
  {
    std::ofstream ofs(file_path);
    ofs << "data";
  }
  {
    std::ofstream ofs(nested_file_path);
    ofs << "nested";
  }

  EXPECT_TRUE(ClearDirectory(root_dir.string()));
  EXPECT_FALSE(fs::exists(file_path));
  EXPECT_FALSE(fs::exists(nested_dir));
  EXPECT_TRUE(fs::exists(root_dir));
}

TEST_F(FileTest, RemoveAll_SafetyChecks) {
  // Basic illegal path
  EXPECT_FALSE(RemoveAll(""));
  EXPECT_FALSE(RemoveAll("/"));

  // Switch to the sandbox directory to test relative path protection
  const auto original_cwd = fs::current_path();
  fs::current_path(test_root_);

  // Verify protection against the current directory
  EXPECT_FALSE(RemoveAll("."));
  EXPECT_TRUE(fs::exists("."));  // Verify the directory was not deleted

  // Verify protection against the parent directory
  EXPECT_FALSE(RemoveAll(".."));
  EXPECT_TRUE(fs::exists(".."));  // Verify the directory was not deleted

  // Verify protection against an absolute ancestor path.
  const auto parent_abs = fs::canonical("..");
  EXPECT_FALSE(RemoveAll(parent_abs.string()));
  EXPECT_TRUE(fs::exists(parent_abs));
  EXPECT_TRUE(fs::exists(test_root_));

  // Switch back to the original directory
  fs::current_path(original_cwd);
}

TEST_F(FileTest, CopyFileAndDir) {
  const auto from_file = GetTestPath("from.txt");
  const auto to_file = GetTestPath("to.txt");

  {
    std::ofstream ofs(from_file);
    ofs << "data";
  }

  ASSERT_TRUE(CopyFile(from_file.string(), to_file.string()));
  ASSERT_TRUE(fs::exists(to_file));
  std::string content;
  ASSERT_TRUE(GetContent(to_file.string(), &content));
  EXPECT_EQ(content, "data");

  const auto from_dir = GetTestPath("from_dir");
  const auto to_dir = GetTestPath("to_dir");
  fs::create_directories(from_dir / "sub");
  {
    std::ofstream ofs(from_dir / "f.txt");
    ofs << "sub-data";
  }

  ASSERT_TRUE(CopyDir(from_dir.string(), to_dir.string()));
  EXPECT_TRUE(fs::is_directory(to_dir / "sub"));
  EXPECT_TRUE(fs::exists(to_dir / "f.txt"));
}

TEST_F(FileTest, Enumeration) {
  const auto dir1 = GetTestPath("dir1");
  const auto file1 = GetTestPath("file1.txt");
  const auto file2 = GetTestPath("file2.log");
  fs::create_directory(dir1);
  { std::ofstream ofs(file1); }
  { std::ofstream ofs(file2); }

  EXPECT_THAT(ListSubPaths(test_root_.string(), FileTypeFilter::All),
              UnorderedElementsAre(dir1, file1, file2));
  EXPECT_THAT(ListSubPaths(test_root_.string(), FileTypeFilter::Directories),
              ElementsAre(dir1));
  EXPECT_THAT(ListSubPaths(test_root_.string(), FileTypeFilter::Files),
              UnorderedElementsAre(file1, file2));

  // Glob
  EXPECT_THAT(Glob((test_root_ / "*.txt").string()),
              ElementsAre(file1.string()));
  EXPECT_THAT(Glob((test_root_ / "*.*").string()),
              UnorderedElementsAre(file1.string(), file2.string()));
  EXPECT_THAT(Glob((test_root_ / "file?.log").string()),
              ElementsAre(file2.string()));
}

TEST_F(FileTest, GetAbsolutePath) {
  // The relative path is already an absolute path
  EXPECT_EQ("/var/log", GetAbsolutePath("/home/work", "/var/log"));
  EXPECT_EQ("/var/log", GetAbsolutePath("/home/work", "/var/lib/../log"));

  // Basic concatenation
  // Note: weakly_canonical may not change the path without actually creating
  // the directory For test stability, we assume the path format is canonical
  EXPECT_EQ(fs::path("/home/work/data.txt").string(),
            GetAbsolutePath("/home/work", "data.txt"));

  // Empty prefix, based on the current working directory
  const std::string expected_path =
      fs::weakly_canonical(fs::current_path() / "xx.txt").string();
  EXPECT_EQ(expected_path, GetAbsolutePath("", "xx.txt"));
}

TEST_F(FileTest, GetProtoFromFileLoadsBinaryBinFile) {
  proto::UnitTest message;
  message.set_class_name("BinaryProto");
  const auto bin_path = GetTestPath("message.bin");

  ASSERT_TRUE(SetProtoToBinaryFile(message, bin_path.string()));

  proto::UnitTest read_message;
  ASSERT_TRUE(GetProtoFromFile(bin_path.string(), &read_message));
  EXPECT_EQ(read_message.class_name(), "BinaryProto");
}

TEST_F(FileTest, GetProtoFromFileLoadsJsonByExtension) {
  const auto json_path = GetTestPath("message.json");
  {
    std::ofstream ofs(json_path);
    ofs << R"({"className": "JsonProto"})";
  }

  proto::UnitTest read_message;
  ASSERT_TRUE(GetProtoFromFile(json_path.string(), &read_message));
  EXPECT_EQ(read_message.class_name(), "JsonProto");
}

TEST_F(FileTest, GetProtoFromFileHonorsExplicitTextFormat) {
  proto::UnitTest message;
  message.set_class_name("BinaryProto");
  const auto bin_path = GetTestPath("message.bin");

  ASSERT_TRUE(SetProtoToBinaryFile(message, bin_path.string()));

  proto::UnitTest read_message;
  read_message.set_class_name("unchanged");
  EXPECT_FALSE(GetProtoFromFile(bin_path.string(), &read_message,
                                ProtoFileFormat::Text));
  EXPECT_EQ(read_message.class_name(), "unchanged");
}

TEST_F(FileTest, GetProtoFromFileHonorsExplicitBinaryFormat) {
  proto::UnitTest message;
  message.set_class_name("TextProto");
  const auto text_path = GetTestPath("message.pb.txt");

  ASSERT_TRUE(SetProtoToASCIIFile(message, text_path.string()));

  proto::UnitTest read_message;
  read_message.set_class_name("unchanged");
  EXPECT_FALSE(GetProtoFromFile(text_path.string(), &read_message,
                                ProtoFileFormat::Binary));
  EXPECT_EQ(read_message.class_name(), "unchanged");
}

}  // namespace common
}  // namespace cyber
}  // namespace apollo
