#include <otsos/walk/report_path.hpp>
#include <otsos/walk/list_files.hpp>

#include <gtest/gtest.h>

#include <unistd.h>

#include <system_error>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    class ReportPathTest : public ::testing::Test
    {
    protected:
        fs::path base;

        void SetUp() override
        {
            const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
            base = fs::temp_directory_path() / (std::string("otsos_report_path_test-") + info->name());

            fs::remove_all(base);
            fs::create_directories(base);
        }

        void TearDown() override
        {
            std::error_code ec;
            fs::remove_all(base, ec);
        }

        void touch(const fs::path& rel) const
        {
            fs::create_directories((base / rel).parent_path());
            std::ofstream file(base / rel);
            ASSERT_TRUE(file.is_open());
        }
    };
}

TEST_F(ReportPathTest, RootIsDirectory)
{
    EXPECT_FALSE(otsos::walk::check_root(base));
}

TEST_F(ReportPathTest, RootMissing)
{
    EXPECT_EQ(otsos::walk::check_root(base / "nope"), std::errc::no_such_file_or_directory);
}

TEST_F(ReportPathTest, RootIsFile)
{
    touch("file");
    EXPECT_EQ(otsos::walk::check_root(base / "file"), std::errc::not_a_directory);
}

TEST_F(ReportPathTest, RootEmptyPath)
{
    EXPECT_EQ(otsos::walk::check_root(""), std::errc::no_such_file_or_directory);
}

TEST_F(ReportPathTest, RootUnderFile)
{
    //* stat на "file/x" даёт ENOTDIR, а не ENOENT
    touch("file");
    EXPECT_TRUE(otsos::walk::check_root(base / "file" / "x"));
}

TEST_F(ReportPathTest, RootClosed)
{
    if(::geteuid() == 0)
        GTEST_SKIP() << "root читает каталог и без прав";

    const fs::path root = base / "rootfs";
    fs::create_directories(root);
    fs::permissions(root, fs::perms::none, fs::perm_options::replace);

    const std::error_code ec = otsos::walk::check_root(root);

    fs::permissions(root, fs::perms::owner_all, fs::perm_options::replace);
    EXPECT_EQ(ec, std::errc::permission_denied);
}

TEST_F(ReportPathTest, RelativeWithForwardSlashes)
{
    EXPECT_EQ(otsos::walk::report_path(base / "usr" / "lib" / "libssl.so", base), "usr/lib/libssl.so");
}

TEST_F(ReportPathTest, RootWithTrailingSlash)
{
    const fs::path root = base.string() + "/";
    EXPECT_EQ(otsos::walk::report_path(base / "lib" / "x", root), "lib/x");
}

TEST_F(ReportPathTest, RootIsFilesystemRoot)
{
    EXPECT_EQ(otsos::walk::report_path("/etc/passwd", "/"), "etc/passwd");
}

TEST_F(ReportPathTest, RootIsRelative)
{
    EXPECT_EQ(otsos::walk::report_path("./lib/x", "."), "lib/x");
    EXPECT_EQ(otsos::walk::report_path("fw/lib/x", "fw"), "lib/x");
}

TEST_F(ReportPathTest, ByteOrderNotPathOrder)
{
    //* fs::path ставит "lib/x" раньше "lib-old", эталон на Python — наоборот
    ASSERT_LT(fs::path("lib/x"), fs::path("lib-old"));

    const otsos::walk::Files files = { base / "lib" / "x", base / "lib-old" };
    const std::vector<std::string> expected = { "lib-old", "lib/x" };

    EXPECT_EQ(otsos::walk::report_paths(files, base), expected);
}

TEST_F(ReportPathTest, HighBytesSortAfterAscii)
{
    //* Байты от 0x80 (UTF-8, не-UTF-8 имена) идут после ASCII, как unsigned char
    const otsos::walk::Files files = { base / "\xd0\xb0", base / "z" };
    const std::vector<std::string> expected = { "z", "\xd0\xb0" };

    EXPECT_EQ(otsos::walk::report_paths(files, base), expected);
}

TEST_F(ReportPathTest, FromListFiles)
{
    touch("lib/x");
    touch("lib-old");
    touch("bin/busybox");

    const auto result = otsos::walk::list_files(base);
    ASSERT_TRUE(result.errors.empty());

    const std::vector<std::string> expected = { "bin/busybox", "lib-old", "lib/x" };
    EXPECT_EQ(otsos::walk::report_paths(result.files, base), expected);
}
