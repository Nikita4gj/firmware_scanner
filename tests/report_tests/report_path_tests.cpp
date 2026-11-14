#include <binoriq/report/report_path.hpp>
#include <binoriq/walk/list_files.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <string>
#include <vector>

//* У check_root два исхода, имена тестов называют исход:
//* Accepts: true и чистый ec, корень можно обходить;
//* Reports: false и ошибка в ec, это кривой вход

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::report::check_root;
    using binoriq::report::report_path;
    using binoriq::report::report_paths;
    using binoriq::walk::Files;
    using binoriq::walk::list_files;

    using std::errc;

    class CheckRootTest      : public TempDirTest      {};
    class CheckRootPermsTest : public TempDirPermsTest {};
    class ReportPathsTest    : public TempDirTest      {};
}

TEST_F(CheckRootTest, AcceptsDirectory)
{
    std::error_code ec;

    const bool accepted = check_root(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(accepted) << ec.message();
}

TEST_F(CheckRootTest, AcceptsDirectoryAndClearsStaleErrorCode)
{
    std::error_code ec = std::make_error_code(errc::permission_denied);

    const bool accepted = check_root(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(accepted) << ec.message();
}

TEST_F(CheckRootTest, ReportsMissing)
{
    const fs::path root = path_to_root / "missing";

    std::error_code ec;

    const bool accepted = check_root(root, ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_FALSE(accepted) << "check_root принял корень, который должен отвергнуть";
}

TEST_F(CheckRootTest, ReportsEmptyPath)
{
    std::error_code ec;

    const bool accepted = check_root("", ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_FALSE(accepted) << "check_root принял корень, который должен отвергнуть";
}

TEST_F(CheckRootTest, ReportsFile)
{
    const fs::path root = path_to_root / "file";

    ASSERT_NO_FATAL_FAILURE(create_file(root));

    std::error_code ec;

    const bool accepted = check_root(root, ec);

    EXPECT_EQ(ec, errc::not_a_directory) << ec.message();
    EXPECT_FALSE(accepted) << "check_root принял корень, который должен отвергнуть";
}

TEST_F(CheckRootPermsTest, ReportsNoReadPermission)
{
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root, fs::perms::none));

    std::error_code ec;

    const bool accepted = check_root(path_to_root, ec);

    EXPECT_EQ(ec, errc::permission_denied) << ec.message();
    EXPECT_FALSE(accepted) << "check_root принял корень, который должен отвергнуть";
}

//* Ожидается строка: fs::path счёл бы "a//b" равным "a/b"

TEST(ReportPathTest, RelativeWithForwardSlashes)
{
    EXPECT_EQ(report_path(fs::path("/fw") / "usr" / "lib" / "libssl.so", "/fw"), "usr/lib/libssl.so");
}

TEST(ReportPathTest, RootWithTrailingSlash)
{
    EXPECT_EQ(report_path("/fw/lib/x", "/fw/"), "lib/x");
}

TEST(ReportPathTest, RootIsFilesystemRoot)
{
    EXPECT_EQ(report_path("/etc/passwd", "/"), "etc/passwd");
}

TEST(ReportPathTest, RootIsDot)
{
    EXPECT_EQ(report_path("./lib/x", "."), "lib/x");
}

TEST(ReportPathTest, RootIsRelative)
{
    EXPECT_EQ(report_path("fw/lib/x", "fw"), "lib/x");
}

//* fs::path ставит "lib/x" раньше "lib-old", эталон на Python наоборот
TEST_F(ReportPathsTest, ByteOrderNotPathOrder)
{
    ASSERT_LT(fs::path("lib/x"), fs::path("lib-old")) << "fs::path сравнивает иначе, тест ничего не проверяет";

    const Files files = { path_to_root / "lib" / "x", path_to_root / "lib-old" };
    const std::vector<std::string> expected = { "lib-old", "lib/x" };

    EXPECT_THAT(report_paths(files, path_to_root), ::testing::ElementsAreArray(expected));
}

//* Байты от 0x80 (UTF-8, не-UTF-8 имена) идут после ASCII, как unsigned char
TEST_F(ReportPathsTest, HighBytesSortAfterAscii)
{
    const Files files = { path_to_root / "\xd0\xb0", path_to_root / "z" };
    const std::vector<std::string> expected = { "z", "\xd0\xb0" };

    EXPECT_THAT(report_paths(files, path_to_root), ::testing::ElementsAreArray(expected));
}

TEST_F(ReportPathsTest, FromListFiles)
{
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "lib/x"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "lib-old"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "bin/busybox"));

    const auto result = list_files(path_to_root);
    ASSERT_THAT(result.errors, ::testing::IsEmpty());

    const std::vector<std::string> expected = { "bin/busybox", "lib-old", "lib/x" };

    EXPECT_THAT(report_paths(result.files, path_to_root), ::testing::ElementsAreArray(expected));
}
