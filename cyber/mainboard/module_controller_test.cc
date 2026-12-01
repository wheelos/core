#include "cyber/mainboard/module_controller.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "gtest/gtest.h"

namespace apollo {
namespace cyber {
namespace mainboard {
namespace {

namespace fs = std::filesystem;

class ModuleControllerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    const char* tmpdir = std::getenv("TEST_TMPDIR");
    fs::path base = tmpdir ? fs::path(tmpdir) : fs::temp_directory_path();
    root_ = base / (std::string("module_controller_test_") + info->name());
    fs::remove_all(root_);
    fs::create_directories(root_ / "lib" / "components" / "alpha");
    fs::create_directories(root_ / "lib" / "components" / "beta");
    Touch(root_ / "lib" / "components" / "alpha" / "libalpha.so");
    Touch(root_ / "lib" / "components" / "alpha" / "libshared.so");
    Touch(root_ / "lib" / "components" / "beta" / "libshared.so");
  }

  void TearDown() override { fs::remove_all(root_); }

  static void Touch(const fs::path& path) {
    std::ofstream out(path);
    out << "stub";
  }

  fs::path root_;
};

TEST_F(ModuleControllerTest, ResolvesExplicitAndShortAndUniqueBarePaths) {
  std::string resolved;
  const std::string work_root = root_.string();

  EXPECT_TRUE(ModuleController::ResolveModuleLibrary(
      work_root, "lib/components/alpha/libalpha.so", &resolved));
  EXPECT_EQ(resolved, (root_ / "lib/components/alpha/libalpha.so").string());

  EXPECT_TRUE(ModuleController::ResolveModuleLibrary(
      work_root, "alpha/libalpha.so", &resolved));
  EXPECT_EQ(resolved, (root_ / "lib/components/alpha/libalpha.so").string());

  EXPECT_TRUE(ModuleController::ResolveModuleLibrary(
      work_root, "libalpha.so", &resolved));
  EXPECT_EQ(resolved, (root_ / "lib/components/alpha/libalpha.so").string());
}

TEST_F(ModuleControllerTest, RejectsAmbiguousBareAndMissingAndTraversalPaths) {
  std::string resolved;
  const std::string work_root = root_.string();

  EXPECT_FALSE(ModuleController::ResolveModuleLibrary(
      work_root, "libshared.so", &resolved));
  EXPECT_TRUE(ModuleController::ResolveModuleLibrary(
      work_root, "beta/libshared.so", &resolved));
  EXPECT_EQ(resolved, (root_ / "lib/components/beta/libshared.so").string());

  EXPECT_FALSE(ModuleController::ResolveModuleLibrary(
      work_root, "libmissing.so", &resolved));
  EXPECT_FALSE(ModuleController::ResolveModuleLibrary(
      work_root, "alpha/../../libalpha.so", &resolved));
}

}  // namespace
}  // namespace mainboard
}  // namespace cyber
}  // namespace apollo
