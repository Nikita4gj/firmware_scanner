#include <binoriq/scan/FirmwareScanner.hpp>
#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/scan/ScanResult.hpp>
#include <binoriq/elf/ElfErrors.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/layers/Layer.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/dump.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>
#include <binoriq/version.hpp>

#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <string>
#include <vector>

//* build_document собирает Document из готового ScanResult. Тесты с настоящим
//* обходом проверяют путь от дерева до Document, тесты на ScanResult, собранном
//* руками, проверяют компоненты L1, перевод ec в код, сортировку и stats

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::report::build_document;
    using binoriq::report::ReportErrors;
    using binoriq::report::Confidence;
    using binoriq::report::Component;
    using binoriq::report::FileError;
    using binoriq::report::MatchKind;
    using binoriq::report::Document;
    using binoriq::report::escape;
    using binoriq::report::Status;
    using binoriq::report::Stats;
    using binoriq::report::dump;

    using binoriq::layers::l1::PackageRecord;
    using binoriq::layers::l1::Manager;
    using binoriq::layers::l1::Version;

    using binoriq::scan::FirmwareScanner;
    using binoriq::scan::ScanResult;
    using binoriq::scan::ScanError;

    using binoriq::layers::Observation;
    using binoriq::layers::Layer;

    using binoriq::elf::ElfErrors;
    using binoriq::version;
    using std::errc;

    //* Наблюдение L1 для ScanResult, собранного руками: путь полный, как его
    //* отдаёт сканер, version = std::nullopt — пакет без поля версии
    Observation make_observation(fs::path path,
                                 Manager manager,
                                 std::string name,
                                 Version version,
                                 std::string record,
                                 std::uint64_t offset = 0)
    {
        return Observation{
            .layer   = Layer::l1,
            .path    = std::move(path),
            .offset  = offset,
            .payload = PackageRecord{
                .manager = manager,
                .name    = std::move(name),
                .version = std::move(version),
                .record  = std::move(record)
            }
        };
    }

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

//* Наблюдения L1 становятся компонентами: kind по менеджеру, слой и высокая
//* уверенность, а version из записи попадает в id

TEST(BuildDocumentComponentsTest, BuildsComponentsFromObservations)
{
    const ScanResult scanned{
        .files        = { "fw/bin/busybox" },
        .elf          = { "fw/bin/busybox" },
        .errors       = {},
        .observations = {
            make_observation("fw/usr/lib/opkg/status", Manager::opkg, "busybox", "1.36.1",
                             "Package: busybox\nVersion: 1:1.36.1-1\nStatus: install ok installed"),
            make_observation("fw/lib/apk/db/installed", Manager::apk, "musl", "1.2.5",
                             "P:musl\nV:1.2.5-r1"),
        },
    };

    const Document document = build_document(scanned, "fw");

    ASSERT_EQ(document.components.size(), 2);
    EXPECT_EQ(document.status, Status::ok);

    const Component& busybox = document.components[0];

    EXPECT_EQ(busybox.id(), "busybox@1.36.1");
    EXPECT_EQ(busybox.layer, Layer::l1);
    EXPECT_EQ(busybox.confidence, Confidence::high);

    ASSERT_EQ(busybox.evidence.size(), 1);

    EXPECT_EQ(busybox.evidence[0].kind, MatchKind::opkg_record);
    EXPECT_EQ(busybox.evidence[0].path, "usr/lib/opkg/status");

    ASSERT_TRUE(busybox.evidence[0].offset.has_value());

    EXPECT_EQ(busybox.evidence[0].offset.value(), std::uint64_t{0});
    EXPECT_EQ(busybox.evidence[0].match.text,
              "Package: busybox\\x0aVersion: 1:1.36.1-1\\x0aStatus: install ok installed");
    EXPECT_FALSE(busybox.evidence[0].match.truncated);
    EXPECT_FALSE(busybox.evidence[0].signature_id.has_value());

    const Component& musl = document.components[1];

    EXPECT_EQ(musl.id(), "musl@1.2.5");
    EXPECT_EQ(musl.layer, Layer::l1);
    EXPECT_EQ(musl.confidence, Confidence::high);

    ASSERT_EQ(musl.evidence.size(), 1);

    EXPECT_EQ(musl.evidence[0].kind, MatchKind::apk_record);
    EXPECT_EQ(musl.evidence[0].path, "lib/apk/db/installed");

    ASSERT_TRUE(musl.evidence[0].offset.has_value());

    EXPECT_EQ(musl.evidence[0].offset.value(), std::uint64_t{0});
}

//* Пакет без версии: в id "name@?", в version — monostate

TEST(BuildDocumentComponentsTest, BuildsComponentWithMonostateVersion)
{
    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {},
        .observations = {
            make_observation("fw/lib/apk/db/installed", Manager::apk, "custom-app",
                             std::nullopt, "P:custom-app"),
        },
    };

    const Document document = build_document(scanned, "fw");

    ASSERT_EQ(document.components.size(), 1);

    const Component& component = document.components.front();

    EXPECT_EQ(component.id(), "custom-app@?");
    EXPECT_TRUE(std::holds_alternative<Component::empty_version_t>(component.version));
}

//* Один пакет из двух баз: один компонент, evidence объединён и отсортирован
//* по пути (правило 2), а не по порядку наблюдений

TEST(BuildDocumentComponentsTest, BuildsDeduplicatedComponentsAndMergedEvidence)
{
    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {},
        .observations = {
            make_observation("fw/usr/lib/opkg/status", Manager::opkg, "shared", "1.0",
                             "Package: shared\nVersion: 1.0\nStatus: install ok installed"),
            make_observation("fw/lib/apk/db/installed", Manager::apk, "shared", "1.0",
                             "P:shared\nV:1.0-r0"),
        },
    };

    const Document document = build_document(scanned, "fw");

    ASSERT_EQ(document.components.size(), 1);

    const Component& component = document.components.front();

    EXPECT_EQ(component.id(), "shared@1.0");

    ASSERT_EQ(component.evidence.size(), 2);

    EXPECT_EQ(component.evidence[0].path, "lib/apk/db/installed");
    EXPECT_EQ(component.evidence[0].kind, MatchKind::apk_record);
    EXPECT_EQ(component.evidence[1].path, "usr/lib/opkg/status");
    EXPECT_EQ(component.evidence[1].kind, MatchKind::opkg_record);
}

//* При одинаковом пути evidence сортируются по смещению (правило 2)

TEST(BuildDocumentComponentsTest, BuildsMergedEvidenceSortedByOffset)
{
    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {},
        .observations = {
            make_observation("fw/usr/lib/opkg/status", Manager::opkg, "shared", "1.0",
                             "Package: shared\nVersion: 1.0\nStatus: install ok installed", 200),
            make_observation("fw/usr/lib/opkg/status", Manager::opkg, "shared", "1.0",
                             "Package: shared\nVersion: 1.0\nStatus: install ok installed", 40),
        },
    };

    const Document document = build_document(scanned, "fw");

    ASSERT_EQ(document.components.size(), 1);

    const Component& component = document.components.front();

    ASSERT_EQ(component.evidence.size(), 2);
    ASSERT_TRUE(component.evidence[0].offset.has_value());
    ASSERT_TRUE(component.evidence[1].offset.has_value());

    EXPECT_EQ(component.evidence[0].offset.value(), std::uint64_t{40});
    EXPECT_EQ(component.evidence[1].offset.value(), std::uint64_t{200});
}

//* Два абсолютно одинаковых наблюдения — одна улика (std::ranges::unique)

TEST(BuildDocumentComponentsTest, BuildsDeduplicatedEvidence)
{
    const Observation observation = make_observation(
        "fw/usr/lib/opkg/status", Manager::opkg, "busybox", "1.36.1",
        "Package: busybox\nVersion: 1.36.1\nStatus: install ok installed");

    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {},
        .observations = { observation, observation },
    };

    const Document document = build_document(scanned, "fw");

    ASSERT_EQ(document.components.size(), 1);

    EXPECT_EQ(document.components.front().evidence.size(), 1);
}

//* Ошибки на один путь с разными ec дают одну запись read_failed, а сами
//* записи идут по экранированному пути (правило 2)

TEST(BuildDocumentCodesTest, BuildsSortedFileErrorsWithoutDuplicates)
{
    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {
            ScanError{ .path = "fw/b", .ec = std::make_error_code(errc::io_error) },
            ScanError{ .path = "fw/a", .ec = std::make_error_code(errc::no_such_file_or_directory) },
            ScanError{ .path = "fw/a", .ec = std::make_error_code(errc::io_error) },
        },
        .observations = {},
    };

    const Document document = build_document(scanned, "fw");

    EXPECT_EQ(document.status, Status::partial);
    EXPECT_EQ(document.file_errors, (std::vector<FileError>{
        FileError{ .path = "a", .code = ReportErrors::read_failed },
        FileError{ .path = "b", .code = ReportErrors::read_failed },
    }));
}

TEST(BuildDocumentSummaryTest, BuildsFromEmptyScanResult)
{
    const ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {},
        .observations = {},
    };

    const Document document = build_document(scanned, "fw");

    EXPECT_EQ(document.status, Status::ok);
    EXPECT_EQ(document.stats, (Stats{ .files_seen = 0, .elf_files = 0, .files_with_errors = 0 }));
    EXPECT_TRUE(document.components.empty());
    EXPECT_TRUE(document.file_errors.empty());
}

//* files_with_errors считает уникальные пути, а не записи (правило 7):
//* две ошибки на один каталог — один файл с ошибкой

TEST(BuildDocumentSummaryTest, BuildsCorrectStats)
{
    ScanResult scanned{
        .files        = {},
        .elf          = {},
        .errors       = {
            ScanError{ .path = "fw/dir", .ec = std::make_error_code(errc::permission_denied) },
            ScanError{ .path = "fw/dir", .ec = std::make_error_code(errc::permission_denied) },
        },
        .observations = {},
    };

    for(std::size_t i = 0; i < 10; ++i)
        scanned.files.emplace_back(fs::path("fw") / ("file" + std::to_string(i)));

    scanned.elf = { scanned.files[0], scanned.files[1], scanned.files[2] };

    const Document document = build_document(scanned, "fw");

    EXPECT_EQ(document.stats, (Stats{ .files_seen = 10, .elf_files = 3, .files_with_errors = 1 }));
}
