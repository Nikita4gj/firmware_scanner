#include <binoriq/report/report_path.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {
    namespace fs = std::filesystem;

    using binoriq::report::report_path;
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
