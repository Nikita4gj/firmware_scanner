#include <binoriq/scan/FirmwareScanner.hpp>
#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/scan/ScanResult.hpp>
#include <binoriq/elf/ElfErrors.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/dump.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>
#include <binoriq/version.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <string>
#include <vector>

//* build_document собирает Document из готового ScanResult. Тесты с настоящим
//* обходом проверяют путь от дерева до Document, тесты на ScanResult, собранном
//* руками, проверяют перевод ec в код

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::scan::FirmwareScanner;
    using binoriq::report::build_document;
    using binoriq::report::ReportErrors;
    using binoriq::scan::ScanResult;
    using binoriq::report::FileError;
    using binoriq::scan::ScanError;
    using binoriq::report::dump;
    using binoriq::report::escape;
    using binoriq::report::Document;
    using binoriq::report::Status;
    using binoriq::report::Stats;
    using binoriq::elf::ElfErrors;
    using binoriq::version;

    using std::errc;

    class BuildDocumentTest      : public TempDirTest      {};
    class BuildDocumentPermsTest : public TempDirPermsTest {};
}

//* ok: обход собрал elf и ошибки нет, статус и stats на месте, компонентов нет

TEST_F(BuildDocumentTest, BuildsWithoutErrors)
{
    const fs::path root = path_to_root / "rootfs";

    ASSERT_NO_FATAL_FAILURE(create_dir(root));
    ASSERT_NO_FATAL_FAILURE(create_dir(root / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_file(root / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(root / "top.txt"));

    std::error_code ec;

    const auto scanned = FirmwareScanner{}.scan(root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(scanned.has_value()) << ec.message();

    const auto document = build_document(*scanned, root);

    EXPECT_EQ(document, (Document{
        .input           = escape(root.native()),
        .status          = Status::ok,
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

    const auto scanned = FirmwareScanner{}.scan(root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(scanned.has_value()) << ec.message();

    const auto document = build_document(*scanned, root);

    EXPECT_TRUE(document.status == Status::partial);
    EXPECT_EQ(document.file_errors, (std::vector<FileError>{
        { .path = "a\\xff", .code = ReportErrors::permission_denied },
        { .path = "ab",     .code = ReportErrors::permission_denied },
    }));
    EXPECT_EQ(document.stats, (Stats{ .files_seen = 2, .elf_files = 0, .files_with_errors = 2 }));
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

    const auto scanned = FirmwareScanner{}.scan(root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(scanned.has_value()) << ec.message();

    const auto document = build_document(*scanned, root);

    EXPECT_EQ(dump(document), R"json({"components":[],"file_errors":[{"code":"permission_denied","message":"permission denied","path":"secret"}],"input":{"path":")json" + escape(root.native()) + R"json("},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":1,"files_seen":1,"files_with_errors":1},"status":"partial"}
)json");
}

//* input экранируется (правило 3): байт не из UTF-8 становится \xff, кириллица остаётся

TEST_F(BuildDocumentTest, BuildsEscapingInput)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));

    std::error_code ec;

    const auto scanned = FirmwareScanner{}.scan(path_to_root / "rootfs", ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(scanned.has_value()) << ec.message();

    const auto document = build_document(*scanned, "proшивка\xff root");

    EXPECT_EQ(document.input, "pro\xd1\x88\xd0\xb8\xd0\xb2\xd0\xba\xd0\xb0\\xff root");
}

//* Перевод ec в код схемы (правило 4.6): код ElfErrors переходит в свой класс
//* и не растворяется в read_failed

TEST(BuildDocumentCodesTest, BuildsMappingElfCode)
{
    const ScanResult scanned{
        .files        = { "fw/bin/broken" },
        .elf          = { "fw/bin/broken" },
        .errors       = { ScanError{ .path = "fw/bin/broken", .ec = ElfErrors::file_parse_failed } },
        .observations = {},
    };

    const auto document = build_document(scanned, "fw");

    EXPECT_EQ(document.file_errors, (std::vector<FileError>{
        { .path = "bin/broken", .code = ReportErrors::parse_failed },
    }));
}

//* Разные ec с одним кодом на одном пути: в выводе одна запись. Иначе
//* file_errors получил бы дубль, а схема их отклоняет (uniqueItems, правило 2)

TEST(BuildDocumentCodesTest, BuildsMergingSameCodeOnOnePath)
{
    const ScanResult scanned{
        .files        = { "fw/etc/config" },
        .elf          = {},
        .errors       = {
            ScanError{ .path = "fw/etc/config", .ec = std::make_error_code(errc::io_error) },
            ScanError{ .path = "fw/etc/config", .ec = std::make_error_code(errc::no_such_file_or_directory) },
        },
        .observations = {},
    };

    const auto document = build_document(scanned, "fw");

    EXPECT_EQ(document.file_errors, (std::vector<FileError>{
        { .path = "etc/config", .code = ReportErrors::read_failed },
    }));
}
