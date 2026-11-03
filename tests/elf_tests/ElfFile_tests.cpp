#include <binoriq/elf/ElfErrors.hpp>
#include <binoriq/elf/ElfFile.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>
#include <binoriq/utility/Fd.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fcntl.h>
#include <elf.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <cstddef>
#include <cerrno>
#include <span>

//* У create три исхода, имена тестов называют исход:
//* Accepts — объект ElfFile;
//* Rejects — nullopt и чистый ec, файл прочитан, но это не ELF;
//* Reports — nullopt и ошибка в ec, файл не удалось прочитать или разобрать

namespace {
    namespace fs = std::filesystem;

    using namespace std::string_view_literals;
    using namespace binoriq::test;

    using binoriq::elf::ElfErrors;
    using binoriq::elf::ElfFile;

    using std::errc;

    const fs::path LIBFIXTURE       = BINORIQ_LIBFIXTURE;
    const fs::path LIBFIXTURE_NOSTD = BINORIQ_LIBFIXTURE_NOSTD;

    //* Копия MAX_FILE_SIZE из ElfFile.cpp: снаружи его не видно
    constexpr size_t MAX_FILE_SIZE = 1 << 29;

    constexpr std::byte ELF_MAGIC[] = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };

    //* Копирует Source в path_to_root / "elf". Путь задаётся параметром шаблона, потому что
    //* gtest создаёт тест конструктором по умолчанию и аргументы в него передать нельзя
    template<const fs::path& Source>
    class CopiedElfTest : public TempDirTest
    {
        protected:
            //* Создание и копирование

            CopiedElfTest() = default;

            //* Методы

            void SetUp() override
            {
                TempDirTest::SetUp();

                if(HasFatalFailure())
                    return;

                ASSERT_NO_FATAL_FAILURE(create_copy(Source, elf));
            }

            //* Поля

            const fs::path elf = path_to_root / "elf";
    };

    using ElfFileCreateTest      = CopiedElfTest<LIBFIXTURE>;
    using ElfFileNoStdCreateTest = CopiedElfTest<LIBFIXTURE_NOSTD>;

    class ElfFileCreatePermsTest : public TempDirPermsTest {};

    //* Обрезает файл или дописывает нули. Дописанное ложится дырой (разреженный файл):
    //* места на диске не занимает и пишется мгновенно
    void set_file_size(const fs::path& path, uintmax_t size)
    {
        std::error_code ec;

        fs::resize_file(path, size, ec);
        ASSERT_FALSE(ec) << "Не удалось изменить размер " << path << ": " << ec.message();
    }

    void read_elf_header(const fs::path& path_to_elf, Elf64_Ehdr& header)
    {
        std::ifstream file(path_to_elf, std::ios::binary);
        ASSERT_TRUE(file.is_open()) << "Не удалось открыть на чтение " << path_to_elf;

        file.read(reinterpret_cast<char*>(&header), sizeof(header));
        ASSERT_TRUE(file.good()) << "Не удалось прочитать заголовок ELF из " << path_to_elf;

        //* Смещения в тестах считаются по структурам Elf64
        ASSERT_EQ(header.e_ident[EI_CLASS], ELFCLASS64) << path_to_elf << " собран не под 64 бита";
    }
}

//* Обычные файлы

TEST_F(ElfFileCreateTest, AcceptsElfFile)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value()) << ec.message();
}

TEST_F(ElfFileCreateTest, AcceptsLibfixtureNeeded)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->needed(), ::testing::ElementsAre("libc.so.6"));
}

TEST_F(ElfFileCreateTest, AcceptsLibfixtureSoname)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_EQ(elf_file->soname(), "libfixture.so.1");
}

TEST_F(ElfFileCreateTest, AcceptsLibfixtureExports)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    const auto expected_exports = ElfFile::exports_t{
        {"fixture_add", "FIXTURE_1.0"},
        {"fixture_global_counter", "FIXTURE_1.0"},
        {"fixture_int_mult", "FIXTURE_2.0"},
        {"fixture_int_divide", "FIXTURE_2.0"},
        {"fixture_name_length", "FIXTURE_2.0"}
    };

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->exports(), ::testing::UnorderedElementsAreArray(expected_exports));
}

TEST_F(ElfFileCreateTest, AcceptsLibfixtureImports)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    const auto expected_imports = ElfFile::imports_t{
        {"__cxa_finalize", "GLIBC_2.2.5"},
        {"strlen", "GLIBC_2.2.5"}
    };

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->imports(), ::testing::UnorderedElementsAreArray(expected_imports));
}

TEST_F(ElfFileNoStdCreateTest, AcceptsNostdNeeded)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->needed(), ::testing::IsEmpty());
}

TEST_F(ElfFileNoStdCreateTest, AcceptsNostdSoname)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_EQ(elf_file->soname(), ElfFile::NO_SONAME);
}

TEST_F(ElfFileNoStdCreateTest, AcceptsNostdExports)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    const auto expected_exports = ElfFile::exports_t{
        {"fixture_add", std::string(ElfFile::NO_VERSION)},
        {"fixture_global_counter", std::string(ElfFile::NO_VERSION)},
        {"fixture_int_mult", std::string(ElfFile::NO_VERSION)},
        {"fixture_int_divide", std::string(ElfFile::NO_VERSION)},
        {"fixture_name_length", std::string(ElfFile::NO_VERSION)}
    };

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->exports(), ::testing::UnorderedElementsAreArray(expected_exports));
}

TEST_F(ElfFileNoStdCreateTest, AcceptsNostdImports)
{
    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_THAT(elf_file->imports(), ::testing::IsEmpty());
}

TEST_F(ElfFileCreateTest, AcceptsElfAndClearsStaleErrorCode)
{
    std::error_code ec = std::make_error_code(errc::permission_denied);

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value()) << ec.message();
}

//* path() возвращает путь в том виде, в каком его передали, без нормализации.
//* Поэтому в пути оставлен компонент ".": если бы create нормализовал путь, тест бы упал.
TEST_F(ElfFileCreateTest, AcceptsElfAndKeepsPathAsGiven)
{
    const fs::path path = path_to_root / "." / "elf";

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(elf_file.has_value()) << ec.message();
    EXPECT_EQ(elf_file->path(), path);
}

TEST_F(ElfFileCreateTest, RejectsEmptyFile)
{
    const fs::path path = path_to_root / "empty";

    ASSERT_NO_FATAL_FAILURE(create_file(path));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Файл короче магии: create отсекает его по размеру из fstat, до чтения дело не доходит
TEST_F(ElfFileCreateTest, RejectsTruncatedMagic)
{
    ASSERT_NO_FATAL_FAILURE(set_file_size(elf, sizeof(ELF_MAGIC) - 1));

    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Отличается только последний байт: "\x7f" "ELG"
TEST_F(ElfFileCreateTest, RejectsAlmostElfMagic)
{
    const fs::path path = path_to_root / "almost_elf";

    constexpr std::byte almost_elf[] = {
        ELF_MAGIC[0],
        ELF_MAGIC[1],
        ELF_MAGIC[2],
        std::byte{'G'}
    };

    ASSERT_NO_FATAL_FAILURE(create_file(path, almost_elf));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

TEST_F(ElfFileCreateTest, RejectsNonElfFile)
{
    const fs::path path = path_to_root / "text";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::as_bytes(std::span("not an ELF file"sv))));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Магия на месте, но разбирать файл create отказывается

//* Размер проверяется до чтения остатка, поэтому 512 МиБ в память не попадают
TEST_F(ElfFileCreateTest, ReportsFileTooLarge)
{
    ASSERT_NO_FATAL_FAILURE(set_file_size(elf, MAX_FILE_SIZE + 1));

    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_EQ(ec, ElfErrors::file_too_large) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* LIEF сам не отказывает: по одной магии он строит Binary с CLASS::NONE,
//* и файл отсекает check_valid_elf_header
TEST_F(ElfFileCreateTest, ReportsMagicOnly)
{
    const fs::path path = path_to_root / "magic_only";

    ASSERT_NO_FATAL_FAILURE(create_file(path, ELF_MAGIC));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, ElfErrors::file_parse_failed) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Заголовок обещает сегменты, а файл на нём кончается. LIEF возвращает
//* пустой список сегментов, и файл отсекает check_program_header_count
TEST_F(ElfFileCreateTest, ReportsHeaderWithoutSegments)
{
    ASSERT_NO_FATAL_FAILURE(set_file_size(elf, sizeof(Elf64_Ehdr)));

    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_EQ(ec, ElfErrors::file_parse_failed) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Таблица сегментов цела, а всё, что за ней, отрезано вместе с содержимым DYNAMIC.
//* LIEF находит сегмент DYNAMIC без записей, и файл отсекает check_dynamic_entries
TEST_F(ElfFileCreateTest, ReportsDynamicSegmentWithoutEntries)
{
    Elf64_Ehdr header{};
    ASSERT_NO_FATAL_FAILURE(read_elf_header(elf, header));

    const uintmax_t segments_end = header.e_phoff + uintmax_t{header.e_phnum} * header.e_phentsize;

    ASSERT_NO_FATAL_FAILURE(set_file_size(elf, segments_end));

    std::error_code ec;

    auto elf_file = ElfFile::create(elf, ec);

    EXPECT_EQ(ec, ElfErrors::file_parse_failed) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Ошибки открытия и чтения

TEST_F(ElfFileCreateTest, ReportsMissingFile)
{
    const fs::path path = path_to_root / "missing";

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Каталог открывается на чтение без ошибки, поэтому EISDIR ставит сам create по типу из fstat
TEST_F(ElfFileCreateTest, ReportsDirectory)
{
    const fs::path path = path_to_root / "dir";

    ASSERT_NO_FATAL_FAILURE(create_dir(path));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, errc::is_a_directory) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Из-за O_NOFOLLOW open на ссылке в последнем компоненте пути завершается с ELOOP,
//* даже если ссылка ведёт на настоящий ELF
TEST_F(ElfFileCreateTest, ReportsSymlinkToElf)
{
    const fs::path path = path_to_root / "elf_link";

    ASSERT_NO_THROW(fs::create_symlink(elf, path));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, errc::too_many_symbolic_link_levels) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Права доступа

TEST_F(ElfFileCreatePermsTest, ReportsNoReadPermission)
{
    const fs::path path = path_to_root / "no_perm";

    ASSERT_NO_FATAL_FAILURE(create_file(path, ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(set_perms(path, fs::perms::none));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, errc::permission_denied) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* Особые файлы: FIFO и сокет

//* Писателя нет: open с O_NONBLOCK проходит сразу (без флага он ждал бы писателя),
//* а дальше FIFO отсекается по типу из fstat
TEST_F(ElfFileCreateTest, RejectsFifoWithoutWriter)
{
    const fs::path fifo = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(fifo));

    std::error_code ec;

    auto elf_file = ElfFile::create(fifo, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}

//* open на файле UNIX-сокета всегда завершается с ENXIO:
//* к сокету подключаются через connect, а не open (man 2 open)
TEST_F(ElfFileCreateTest, ReportsSocket)
{
    const fs::path socket = path_to_root / "socket";

    ASSERT_NO_FATAL_FAILURE(create_socket_file(socket));

    std::error_code ec;

    auto elf_file = ElfFile::create(socket, ec);

    EXPECT_EQ(ec, errc::no_such_device_or_address) << ec.message();
    EXPECT_FALSE(elf_file.has_value()) << "create вернул объект, хотя не должен";
}
