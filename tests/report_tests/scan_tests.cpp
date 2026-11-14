#include <binoriq/report/scan.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <string>
#include <array>
#include <cstddef>
#include <vector>

//* У scan два исхода, имена тестов называют исход:
//* Collects: ScanResult собран, чистый ec;
//* Fails: nullopt и ошибка в ec, корень не годится для обхода

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::report::ScanError;
    using binoriq::report::ScanResult;
    using binoriq::report::Stats;
    using binoriq::report::scan;

    using std::errc;

    //* Не ELF: длина как у магии, чтобы исключить влияние длины
    constexpr std::array<std::byte, 4> NOT_MAGIC = {
        std::byte{0xFE},
        std::byte{'X'},
        std::byte{'L'},
        std::byte{'F'}
    };

    const fs::path LIBFIXTURE = BINORIQ_LIBFIXTURE;

    class ScanCollectsTest  : public TempDirTest      {};
    class ScanPermsTest     : public TempDirPermsTest {};
    class ScanRootTest      : public TempDirTest      {};
    class ScanRootPermsTest : public TempDirPermsTest {};
}

//* Обычное дерево: файлы по байтам, elf их подмножество, ошибок нет

TEST_F(ScanCollectsTest, CollectsFilesAndElfs)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "lib"));
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "lib-old"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "bin" / "two", NOT_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "lib-old" / "x.so", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "lib" / "x.so", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "readme.txt"));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_EQ(result->files, (std::vector<std::string>{ "bin/one", "bin/two", "lib-old/x.so",
                                                        "lib/x.so", "readme.txt" }))
        << "по байтам: 'lib-old' раньше 'lib'";
    EXPECT_EQ(result->elf, (std::vector<std::string>{ "bin/one", "lib-old/x.so", "lib/x.so" }));
    EXPECT_THAT(result->errors, ::testing::IsEmpty());
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 5, .elf_files = 3, .files_with_errors = 0 }));
}

//* Небольшой rootfs: libfixture.so опознаётся по магии

TEST_F(ScanCollectsTest, RecognizesRealElf)
{
    ASSERT_NO_FATAL_FAILURE(create_copy(LIBFIXTURE, path_to_root / "libfixture.so"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "notes.txt"));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_EQ(result->elf, (std::vector<std::string>{ "libfixture.so" }));
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 2, .elf_files = 1, .files_with_errors = 0 }));
}

//* Правило 4: ссылки и особые файлы пропускаются молча: ни в files, ни в errors

TEST_F(ScanCollectsTest, SkipsSymlinkAndFifo)
{
    //* Ссылка висячая: обход отсекает её по lstat, ни в files, ни в errors
    ASSERT_NO_THROW(fs::create_symlink("nowhere", path_to_root / "elf_link"));
    ASSERT_NO_FATAL_FAILURE(create_fifo(path_to_root / "pipe"));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_THAT(result->files, ::testing::IsEmpty());
    EXPECT_THAT(result->elf, ::testing::IsEmpty());
    EXPECT_THAT(result->errors, ::testing::IsEmpty());
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 0, .elf_files = 0, .files_with_errors = 0 }));
}

//* Нечитаемый каталог: ошибка с его путём, обход идёт дальше (правило 4)

TEST_F(ScanPermsTest, CollectsLockedDirectory)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "secret"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "secret" / "key", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "top.txt"));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root / "secret", fs::perms::none));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_EQ(result->files, (std::vector<std::string>{ "top.txt" }));
    EXPECT_THAT(result->elf, ::testing::IsEmpty());
    EXPECT_EQ(result->errors, (std::vector<ScanError>{
                                  { .path = "secret", .ec = std::make_error_code(errc::permission_denied) } }));
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 1, .elf_files = 0, .files_with_errors = 1 }));
}

//* Нечитаемый файл: попадает в files (обход его видел), но не ELF, а ошибка

TEST_F(ScanPermsTest, CollectsLockedFile)
{
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "locked", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root / "locked", fs::perms::none));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_EQ(result->files, (std::vector<std::string>{ "locked" }));
    EXPECT_THAT(result->elf, ::testing::IsEmpty());
    EXPECT_EQ(result->errors, (std::vector<ScanError>{
                                  { .path = "locked", .ec = std::make_error_code(errc::permission_denied) } }));
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 1, .elf_files = 0, .files_with_errors = 1 }));
}

//* Порядок байтов и порядок fs::path расходятся на "a" и "a-b" (fs держит
//* "a" префиксом раньше "a-b"): пути ELF и ошибок чтения всё равно достаются
//* тому файлу, о котором они, а не соседям по перестановке

TEST_F(ScanPermsTest, CollectsWhenOrdersMismatch)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "a"));
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "a-b"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "a" / "elffile.so", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "a-b" / "notelf", NOT_MAGIC));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root / "a-b" / "notelf", fs::perms::none));

    std::error_code ec;

    const auto result = scan(path_to_root, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(result.has_value()) << ec.message();
    EXPECT_EQ(result->files, (std::vector<std::string>{ "a-b/notelf", "a/elffile.so" }))
        << "по байтам: '-' раньше '/'";
    EXPECT_EQ(result->elf, (std::vector<std::string>{ "a/elffile.so" }));
    EXPECT_EQ(result->errors, (std::vector<ScanError>{
                                  { .path = "a-b/notelf", .ec = std::make_error_code(errc::permission_denied) } }));
    EXPECT_EQ(result->stats, (Stats{ .files_seen = 2, .elf_files = 1, .files_with_errors = 1 }));
}

//* Корня нет

TEST_F(ScanRootTest, FailsWithMissingRoot)
{
    const fs::path root = path_to_root / "nowhere";

    std::error_code ec;

    const auto result = scan(root, ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_FALSE(result.has_value());
}

//* Корень-файл: не каталог

TEST_F(ScanRootTest, FailsWithRootFile)
{
    const fs::path root = path_to_root / "plain.txt";

    ASSERT_NO_FATAL_FAILURE(create_file(root));

    std::error_code ec;

    const auto result = scan(root, ec);

    EXPECT_EQ(ec, errc::not_a_directory) << ec.message();
    EXPECT_FALSE(result.has_value());
}

//* Закрытый корень не читается

TEST_F(ScanRootPermsTest, FailsWithLockedRoot)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root / "rootfs", fs::perms::none));

    std::error_code ec;

    const auto result = scan(path_to_root / "rootfs", ec);

    EXPECT_EQ(ec, errc::permission_denied) << ec.message();
    EXPECT_FALSE(result.has_value());
}
