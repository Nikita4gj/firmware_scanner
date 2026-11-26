#include <binoriq/scan/FirmwareScanner.hpp>
#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/scan/ScanResult.hpp>
#include <binoriq/layers/Layer.hpp>
#include <helpers/case_name.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <ostream>
#include <variant>
#include <string>
#include <vector>
#include <span>

//* FirmwareScanner обходит дерево, помечает ELF по магии и разбирает базы
//* пакетов L1. Предел размера базы закрыт в классе, здесь своя копия контракта.
//* Имена тестов называют исход сканирования корня:
//* Accepts — optional<ScanResult> и чистый ec (ошибки внутри дерева идут в errors);
//* Reports — nullopt и ошибка в ec (корня нет, не каталог или не читается)

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::scan::FirmwareScanner;
    using binoriq::scan::ScanResult;
    using binoriq::scan::ScanError;

    using binoriq::layers::l1::PackageRecord;
    using binoriq::layers::l1::Manager;

    using binoriq::layers::Observation;
    using binoriq::layers::Layer;

    using binoriq::utility::FileErrors;
    using std::errc;

    constexpr std::size_t MAX_DB_SIZE = std::size_t{64} << 20;

    constexpr std::string_view OPKG_SAMPLE =
        "Package: busybox\nVersion: 1:1.36.1-1\nStatus: install ok installed\n\n";

    constexpr std::string_view APK_SAMPLE = "P:musl\nV:1.2.5-r1\n\n";

    //* Из чего строится файл: текст базы либо готовые байты (ELF-магия).
    //* size > 0 означает sparse-файл, который добивается через resize_file
    struct FileSpec
    {
        fs::path                   path{};
        std::string_view           text{};
        std::span<const std::byte> bytes{};
        std::size_t                size = 0;
    };

    struct ExpectedObservation
    {
        Manager     manager{};
        std::string name{};
        fs::path    path{};

        bool operator==(const ExpectedObservation&) const = default;

        friend void PrintTo(const ExpectedObservation& item, std::ostream* os)
        {
            *os << "{ manager: " << static_cast<int>(item.manager)
                << ", name: " << item.name
                << ", path: " << item.path << " }";
        }
    };

    struct ScannerCase
    {
        std::string_view test_name;

        struct Input
        {
            std::vector<FileSpec> tree{};
            std::vector<fs::path> dirs{};
            bool                  missing_root = false;
            bool                  file_as_root = false;
            bool                  db_symlink   = false;
        } input{};

        struct Output
        {
            bool                             success = false;
            std::error_code                  ec{};
            std::vector<fs::path>            files{};
            std::vector<fs::path>            elf{};
            std::vector<ExpectedObservation> observations{};
            std::vector<ScanError>           errors{};
        } output{};

        friend void PrintTo(const ScannerCase& test_case, std::ostream* os)
        {
            *os << test_case.test_name;
        }
    };

    std::vector<fs::path> prepend_root(std::span<const fs::path> relative, const fs::path& root)
    {
        std::vector<fs::path> full;
        full.reserve(relative.size());

        for(const fs::path& rel : relative)
            full.emplace_back(root / rel);

        return full;
    }

    class FirmwareScannerScanTest : public TempDirTest
    {
        protected:
            //* Поля

            FirmwareScanner scanner;
    };

    class FirmwareScannerScanParamTest : public TempDirTest,
                                         public ::testing::WithParamInterface<ScannerCase>
    {
        protected:
            //* Методы

            //* Пути FileSpec считаются от корня образа, root уже существует
            void build_tree(std::span<const FileSpec> specs, const fs::path& root)
            {
                for(const FileSpec& spec : specs)
                {
                    const fs::path path = root / spec.path;
                    const std::span<const std::byte> bytes = spec.bytes.empty()
                        ? std::as_bytes(std::span(spec.text))
                        : spec.bytes;

                    ASSERT_NO_FATAL_FAILURE(create_file(path, bytes));

                    if(spec.size > 0)
                    {
                        std::error_code resize_ec;

                        fs::resize_file(path, spec.size, resize_ec);

                        ASSERT_FALSE(resize_ec) << resize_ec.message();
                    }
                }
            }

            //* Поля

            FirmwareScanner scanner;
    };

    class FirmwareScannerScanPermsTest : public TempDirPermsTest
    {
        protected:
            //* Поля

            FirmwareScanner scanner;
    };

    const std::vector<ScannerCase> SCANNER_CASES{
        ScannerCase{
            .test_name = "AcceptsElfAndPackageDatabases",
            .input     = {
                .tree = {
                    { .path = "bin/busybox",         .bytes = ELF_MAGIC },
                    { .path = "top.txt" },
                    { .path = "usr/lib/opkg/status", .text = OPKG_SAMPLE },
                },
            },
            .output = {
                .success      = true,
                .files        = { "bin/busybox", "top.txt", "usr/lib/opkg/status" },
                .elf          = { "bin/busybox" },
                .observations = { { .manager = Manager::opkg, .name = "busybox", .path = "usr/lib/opkg/status" } },
            },
        },
        ScannerCase{
            .test_name = "ReportsMissingRoot",
            .input     = {
                .missing_root = true,
            },
            .output = {
                .success = false,
                .ec      = std::make_error_code(errc::no_such_file_or_directory),
            },
        },
        ScannerCase{
            .test_name = "ReportsFileAsRoot",
            .input     = {
                .file_as_root = true,
            },
            .output = {
                .success = false,
                .ec      = std::make_error_code(errc::not_a_directory),
            },
        },
        ScannerCase{
            .test_name = "ReportsDatabaseTooLarge",
            .input     = {
                .tree = { { .path = "lib/apk/db/installed", .size = MAX_DB_SIZE + 1 } },
            },
            .output = {
                .success = true,
                .files   = { "lib/apk/db/installed" },
                .errors  = { ScanError{ .path = "lib/apk/db/installed", .ec = FileErrors::file_too_large } },
            },
        },
        //* Ровно предел: проверка идёт строго на «больше», файл читается и разбирается
        ScannerCase{
            .test_name = "AcceptsDatabaseAtSizeBoundary",
            .input     = {
                .tree = { { .path = "lib/apk/db/installed", .text = APK_SAMPLE, .size = MAX_DB_SIZE } },
            },
            .output = {
                .success      = true,
                .files        = { "lib/apk/db/installed" },
                .observations = { { .manager = Manager::apk, .name = "musl", .path = "lib/apk/db/installed" } },
            },
        },
        ScannerCase{
            .test_name = "AcceptsEmptyDirectory",
            .input     = {},
            .output    = {
                .success = true,
            },
        },
        ScannerCase{
            .test_name = "AcceptsSubdirectoriesWithoutFiles",
            .input     = {
                .dirs = { "a/b/c" },
            },
            .output = {
                .success = true,
            },
        },
        ScannerCase{
            .test_name = "AcceptsEmptyDatabaseFile",
            .input     = {
                .tree = { { .path = "usr/lib/opkg/status" } },
            },
            .output = {
                .success = true,
                .files   = { "usr/lib/opkg/status" },
            },
        },
        ScannerCase{
            .test_name = "AcceptsBothOpkgAndApkDatabases",
            .input     = {
                .tree = {
                    { .path = "usr/lib/opkg/status",  .text = OPKG_SAMPLE },
                    { .path = "lib/apk/db/installed", .text = APK_SAMPLE },
                },
            },
            .output = {
                .success      = true,
                .files        = { "usr/lib/opkg/status", "lib/apk/db/installed" },
                .observations = {
                    { .manager = Manager::opkg, .name = "busybox", .path = "usr/lib/opkg/status" },
                    { .manager = Manager::apk,  .name = "musl",    .path = "lib/apk/db/installed" },
                },
            },
        },
        //* Симлинк базы не проходится обходом: цель за корнем в files не попадает
        ScannerCase{
            .test_name = "AcceptsIgnoringSymlinkToDatabase",
            .input     = {
                .db_symlink = true,
            },
            .output = {
                .success = true,
            },
        },
    };
}

TEST_F(FirmwareScannerScanTest, AcceptsDirectoryAndClearsStaleErrorCode)
{
    const fs::path root = path_to_root / "rootfs";

    ASSERT_NO_FATAL_FAILURE(create_dir(root));

    std::error_code ec = std::make_error_code(errc::permission_denied);

    const std::optional<ScanResult> result = scanner.scan(root, ec);

    EXPECT_FALSE(ec) << ec.message();

    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(result->files.empty());
    EXPECT_TRUE(result->elf.empty());
    EXPECT_TRUE(result->observations.empty());
    EXPECT_TRUE(result->errors.empty());
}

TEST_P(FirmwareScannerScanParamTest, MatchesExpected)
{
    const ScannerCase& test_case = GetParam();
    const fs::path root = path_to_root / "rootfs";

    if(test_case.input.file_as_root)
    {
        ASSERT_NO_FATAL_FAILURE(create_file(root));
    }
    else if(!test_case.input.missing_root)
    {
        ASSERT_NO_FATAL_FAILURE(create_dir(root));
    }

    ASSERT_NO_FATAL_FAILURE(build_tree(test_case.input.tree, root));

    for(const fs::path& dir : test_case.input.dirs)
        ASSERT_NO_FATAL_FAILURE(create_dir(root / dir));

    if(test_case.input.db_symlink)
    {
        ASSERT_NO_FATAL_FAILURE(create_dir(root / "usr/lib/opkg"));
        ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "outside/status",
                                            std::as_bytes(std::span(OPKG_SAMPLE))));
        ASSERT_NO_THROW(fs::create_symlink(path_to_root / "outside/status",
                                           root / "usr/lib/opkg/status"));
    }

    std::error_code ec;

    const std::optional<ScanResult> result = scanner.scan(root, ec);

    const ScannerCase::Output& expected = test_case.output;

    if(!expected.success)
    {
        EXPECT_EQ(ec, expected.ec) << ec.message();
        EXPECT_FALSE(result.has_value());
        return;
    }

    EXPECT_FALSE(ec) << ec.message();

    ASSERT_TRUE(result.has_value());

    const std::vector<fs::path> expected_files = prepend_root(expected.files, root);
    const std::vector<fs::path> expected_elf   = prepend_root(expected.elf, root);

    EXPECT_THAT(result->files, ::testing::UnorderedElementsAreArray(expected_files));
    EXPECT_THAT(result->elf,   ::testing::UnorderedElementsAreArray(expected_elf));

    std::vector<ExpectedObservation> actual_observations;
    actual_observations.reserve(result->observations.size());

    for(const Observation& observation : result->observations)
    {
        EXPECT_EQ(observation.layer, Layer::l1);
        ASSERT_TRUE(std::holds_alternative<PackageRecord>(observation.payload));

        const PackageRecord& package = std::get<PackageRecord>(observation.payload);

        actual_observations.emplace_back(ExpectedObservation{
            .manager = package.manager,
            .name    = package.name,
            .path    = observation.path,
        });
    }

    std::vector<ExpectedObservation> expected_observations = expected.observations;

    for(ExpectedObservation& observation : expected_observations)
        observation.path = root / observation.path;

    EXPECT_THAT(actual_observations, ::testing::UnorderedElementsAreArray(expected_observations));

    std::vector<ScanError> expected_errors = expected.errors;

    for(ScanError& error : expected_errors)
        error.path = root / error.path;

    EXPECT_THAT(result->errors, ::testing::UnorderedElementsAreArray(expected_errors));
}

INSTANTIATE_TEST_SUITE_P(FirmwareScannerCases, FirmwareScannerScanParamTest,
    ::testing::ValuesIn(SCANNER_CASES), case_name<ScannerCase>);

//* Права доступа: сканер читает файлы в двух фазах (ELF и L1), поэтому на
//* нечитаемую базу появляются две ошибки. Проверяется наличие, а не размер:
//* дедупликацию делает build_document

TEST_F(FirmwareScannerScanPermsTest, ReportsUnreadableDatabase)
{
    const fs::path root     = path_to_root / "rootfs";
    const fs::path binary   = root / "bin/busybox";
    const fs::path database = root / "usr/lib/opkg/status";

    ASSERT_NO_FATAL_FAILURE(create_file(binary, ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(database, std::as_bytes(std::span(OPKG_SAMPLE))));
    ASSERT_NO_FATAL_FAILURE(set_perms(database, fs::perms::none));

    std::error_code ec;

    const std::optional<ScanResult> result = scanner.scan(root, ec);

    EXPECT_FALSE(ec) << ec.message();

    ASSERT_TRUE(result.has_value());

    EXPECT_THAT(result->elf, ::testing::ElementsAre(binary));
    EXPECT_TRUE(result->observations.empty());
    EXPECT_THAT(result->errors, ::testing::Contains(ScanError{
        .path = database,
        .ec   = std::make_error_code(errc::permission_denied)
    }));
}

TEST_F(FirmwareScannerScanPermsTest, ReportsUnreadableRoot)
{
    const fs::path root = path_to_root / "rootfs";

    ASSERT_NO_FATAL_FAILURE(create_dir(root));
    ASSERT_NO_FATAL_FAILURE(set_perms(root, fs::perms::none));

    std::error_code ec;

    const std::optional<ScanResult> result = scanner.scan(root, ec);

    EXPECT_EQ(ec, errc::permission_denied) << ec.message();
    EXPECT_FALSE(result.has_value());
}
