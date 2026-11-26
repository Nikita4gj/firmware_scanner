#include <binoriq/report/report_path.hpp>

#include <gtest/gtest.h>

#include <string_view>
#include <filesystem>
#include <ostream>
#include <string>
#include <array>

namespace {
    namespace fs = std::filesystem;

    using binoriq::report::report_path;

    struct PathCase
    {
        std::string_view name;
        fs::path         file;
        fs::path         root;
        std::string_view expected;

        friend void PrintTo(const PathCase& item, std::ostream* out)
        {
            *out << item.name << ": file=" << item.file
                 << ", root=" << item.root << " -> \"" << item.expected << '"';
        }
    };

    std::string case_name(const ::testing::TestParamInfo<PathCase>& info)
    {
        return std::string(info.param.name);
    }

    class ReportPathTest : public ::testing::TestWithParam<PathCase> {};

    const std::array PATH_CASES{
        PathCase{
            .name     = "RelativeWithForwardSlashes",
            .file     = fs::path("/fw") / "usr" / "lib" / "libssl.so",
            .root     = "/fw",
            .expected = "usr/lib/libssl.so",
        },
        PathCase{
            .name     = "RootWithTrailingSlash",
            .file     = "/fw/lib/x",
            .root     = "/fw/",
            .expected = "lib/x",
        },
        PathCase{
            .name     = "RootIsFilesystemRoot",
            .file     = "/etc/passwd",
            .root     = "/",
            .expected = "etc/passwd",
        },
        PathCase{
            .name     = "RootIsDot",
            .file     = "./lib/x",
            .root     = ".",
            .expected = "lib/x",
        },
        PathCase{
            .name     = "RootIsRelative",
            .file     = "fw/lib/x",
            .root     = "fw",
            .expected = "lib/x",
        },
        PathCase{
            .name     = "RelativeWithLeadingDotSlash",
            .file     = "./rootfs/bin/busybox",
            .root     = "./rootfs",
            .expected = "bin/busybox",
        },
        PathCase{
            .name     = "RootWithRepeatedTrailingSlashes",
            .file     = "rootfs/bin/sh",
            .root     = "rootfs//",
            .expected = "bin/sh",
        },
        PathCase{
            .name     = "FileWithRepeatedLeadingSlashes",
            .file     = "///bin/sh",
            .root     = "/",
            .expected = "bin/sh",
        },
        PathCase{
            .name     = "PathsWithParentSegments",
            .file     = "dir/../rootfs/lib/libc.so",
            .root     = "dir/../rootfs",
            .expected = "lib/libc.so",
        },
    };
}

//* Ожидается строка: fs::path счёл бы "a//b" равным "a/b"
TEST_P(ReportPathTest, MatchesExpected)
{
    const PathCase& item = GetParam();

    const std::string result = report_path(item.file, item.root);

    EXPECT_EQ(result, item.expected);
}

INSTANTIATE_TEST_SUITE_P(Normalization, ReportPathTest,
    ::testing::ValuesIn(PATH_CASES), case_name);
