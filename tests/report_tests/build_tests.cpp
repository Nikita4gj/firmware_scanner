#include <binoriq/report/build.hpp>
#include <binoriq/report/dump.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/version.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <string>
#include <span>
#include <array>
#include <cstddef>
#include <vector>

//* У build_document два исхода, имена тестов называют исход:
//* Builds — Document собран;
//* fails — nullopt и ошибка в ec, кривой вход (код 2)

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::report::build_document;
    using binoriq::report::dump;

    using std::errc;

    constexpr std::array<std::byte, 4> ELF_MAGIC = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };
}

class BuildDocumentTest : public TempDirTest {};

class BuildDocumentPermsTest : public TempDirPermsTest {};

class BuildDocumentRootTest : public TempDirTest {};

//* ok: обход собрал elf и ошибки нет, статус и stats на месте, компонентов нет

TEST_F(BuildDocumentTest, BuildsWithoutErrors)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs" / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "top.txt"));

    std::error_code ec;

    const auto document = build_document(path_to_root / "rootfs", "rootfs", ec);

    ASSERT_TRUE(document.has_value()) << ec.message();
    EXPECT_FALSE(ec) << ec.message();
    EXPECT_EQ(*document, (binoriq::report::Document{
        .scanner_name    = "binoriq",
        .scanner_version = std::string(binoriq::version()),
        .input           = "rootfs",
        .status          = binoriq::report::Status::ok,
        .stats           = { .files_seen = 2, .elf_files = 1, .files_with_errors = 0 },
        .components      = {},
        .file_errors     = {},
    }));
}

//* partial: file_errors экранированы и идут по готовым значениям; порядок
//* экранированного не совпадает с сырым (правило 2): сырой 0xff после 'b',
//* готовый "\\xff" раньше, потому что '\\' меньше 'b'

TEST_F(BuildDocumentPermsTest, BuildsSortingEscaped)
{
    const fs::path root = path_to_root / "rootfs";

    ASSERT_NO_FATAL_FAILURE(create_dir(root));
    ASSERT_NO_FATAL_FAILURE(create_file(root / std::string("a\xff")));
    ASSERT_NO_FATAL_FAILURE(create_file(root / "ab"));
    ASSERT_NO_FATAL_FAILURE(set_perms(root / std::string("a\xff"), fs::perms::none));
    ASSERT_NO_FATAL_FAILURE(set_perms(root / "ab", fs::perms::none));

    std::error_code ec;

    const auto document = build_document(root, "rootfs", ec);

    ASSERT_TRUE(document.has_value()) << ec.message();
    EXPECT_TRUE(document->status == binoriq::report::Status::partial);
    EXPECT_EQ(document->file_errors, (std::vector<binoriq::report::FileError>{
        { .path = "a\\xff", .code = binoriq::report::ErrorCode::permission_denied },
        { .path = "ab",     .code = binoriq::report::ErrorCode::permission_denied },
    }));
    EXPECT_EQ(document->stats, (binoriq::report::Stats{ .files_seen = 2, .elf_files = 0,
                                                        .files_with_errors = 2 }));
}

//* Частичное дерево против полного dump: байтовое сравнение с каноном

TEST_F(BuildDocumentPermsTest, BuildsWithCanonicalDump)
{
    const fs::path root = path_to_root / "rootfs";

    ASSERT_NO_FATAL_FAILURE(create_dir(root));
    ASSERT_NO_FATAL_FAILURE(create_dir(root / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_file(root / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_dir(root / "secret"));
    ASSERT_NO_FATAL_FAILURE(set_perms(root / "secret", fs::perms::none));

    std::error_code ec;

    const auto document = build_document(root, "rootfs", ec);

    ASSERT_TRUE(document.has_value()) << ec.message();

    EXPECT_EQ(dump(*document), R"json({"components":[],"file_errors":[{"code":"permission_denied","message":"permission denied","path":"secret"}],"input":{"path":"rootfs"},"scanner":{"name":"binoriq","version":"0.1.0"},"schema_version":"0.2.1","stats":{"elf_files":1,"files_seen":1,"files_with_errors":1},"status":"partial"}
)json");
}

//* Random input тоже экранируется (правило 3): input.path как в разделе про escape

TEST_F(BuildDocumentTest, BuildsEscapingInput)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));

    std::error_code ec;

    const auto document = build_document(path_to_root / "rootfs", "proшивка\xff root", ec);

    ASSERT_TRUE(document.has_value()) << ec.message();
    EXPECT_EQ(document->input, "pro\xd1\x88\xd0\xb8\xd0\xb2\xd0\xba\xd0\xb0\\xff root");
}

//* Кривой вход: scan уходит наружу, документ тоже не собирается

TEST_F(BuildDocumentRootTest, FailsWithMissingRoot)
{
    std::error_code ec;

    const auto document = build_document(path_to_root / "nowhere", "nowhere", ec);

    EXPECT_FALSE(document.has_value());
    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
}
