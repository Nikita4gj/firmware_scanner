#include <otsos/elf/ElfFile.hpp>
#include <helpers/test_dir.hpp>
#include <otsos/utility/Fd.hpp>

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <fcntl.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <cstddef>
#include <cerrno>
#include <span>

//* У create три исхода, имена тестов называют исход:
//* Accepts — объект ElfFile;
//* Rejects — nullopt и чистый ec, файл прочитан, но это не ELF;
//* Reports — nullopt и ошибка в ec, файл прочитать не удалось

namespace {
    namespace fs = std::filesystem;

    using namespace std::string_view_literals;
    using namespace otsos::test;

    using otsos::elf::ElfFile;
    
    using enum std::errc;

    constexpr std::byte elf_magic[] = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };
}

class ElfFileCreateTest      : public TempDirTest      {};
class ElfFileCreatePermsTest : public TempDirPermsTest {};

//* Обычные файлы

TEST_F(ElfFileCreateTest, AcceptsElfMagic)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value());
}

//* create обязан очистить ec сам
TEST_F(ElfFileCreateTest, AcceptsElfAndClearsStaleErrorCode)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));

    std::error_code ec = std::make_error_code(permission_denied);

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value());
}

//* path() возвращает путь в том виде, в каком его передали, без нормализации.
//* Поэтому в пути оставлен компонент "." и надо нормализовать путь.
TEST_F(ElfFileCreateTest, AcceptsElfAndKeepsPathAsGiven)
{
    const fs::path path = path_to_root / "." / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));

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
    EXPECT_FALSE(elf_file.has_value());
}

//* Первые 3 байта магии: read возвращает 0 раньше, чем набралось 4 байта
TEST_F(ElfFileCreateTest, RejectsTruncatedMagic)
{
    const fs::path path = path_to_root / "truncated";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::span(elf_magic).first(3)));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Отличается только последний байт: "\x7f" "ELG"
TEST_F(ElfFileCreateTest, RejectsAlmostElfMagic)
{
    const fs::path path = path_to_root / "almost_elf";

    const std::byte almost_elf[] = {
        elf_magic[0],
        elf_magic[1],
        elf_magic[2],
        std::byte{'G'}
    };

    ASSERT_NO_FATAL_FAILURE(create_file(path, almost_elf));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

TEST_F(ElfFileCreateTest, RejectsNonElfFile)
{
    const fs::path path = path_to_root / "text";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::as_bytes(std::span("not an ELF file"sv))));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Ошибки открытия и чтения

TEST_F(ElfFileCreateTest, ReportsMissingFile)
{
    const fs::path path = path_to_root / "missing";

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, std::make_error_code(no_such_file_or_directory)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Каталог открывается на чтение без ошибки, EISDIR возвращает только read
TEST_F(ElfFileCreateTest, ReportsDirectory)
{
    const fs::path path = path_to_root / "dir";

    ASSERT_NO_FATAL_FAILURE(create_dir(path));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, std::make_error_code(is_a_directory)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Права доступа

TEST_F(ElfFileCreatePermsTest, ReportsNoReadPermission)
{
    const fs::path path = path_to_root / "no_perm";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));
    ASSERT_NO_FATAL_FAILURE(set_perms(path, fs::perms::none));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, std::make_error_code(permission_denied)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Открыть файл по имени можно, если у каталога есть x (поиск).
//* r у каталога даёт только список имён и для open не нужен

TEST_F(ElfFileCreatePermsTest, AcceptsInDirWithReadAndSearch)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root, fs::perms::owner_read | fs::perms::owner_exec));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value());
}

TEST_F(ElfFileCreatePermsTest, AcceptsInDirWithSearchOnly)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root, fs::perms::owner_exec));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(elf_file.has_value());
}

TEST_F(ElfFileCreatePermsTest, ReportsInDirWithReadOnly)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root, fs::perms::owner_read));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, std::make_error_code(permission_denied)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

TEST_F(ElfFileCreatePermsTest, ReportsInDirWithReadWrite)
{
    const fs::path path = path_to_root / "elf";

    ASSERT_NO_FATAL_FAILURE(create_file(path, elf_magic));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root, fs::perms::owner_read | fs::perms::owner_write));

    std::error_code ec;

    auto elf_file = ElfFile::create(path, ec);

    EXPECT_EQ(ec, std::make_error_code(permission_denied)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Особые файлы: FIFO и сокет

//* Писателя нет: open с O_NONBLOCK проходит сразу, read возвращает 0 (конец данных)
TEST_F(ElfFileCreateTest, RejectsFifoWithoutWriter)
{
    const fs::path fifo = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(fifo));

    std::error_code ec;

    auto elf_file = ElfFile::create(fifo, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* Писатель есть, данных нет: read с O_NONBLOCK возвращает EAGAIN
TEST_F(ElfFileCreateTest, RejectsFifoWithWriter)
{
    const fs::path fifo = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(fifo));

    //* Писатель открывается через O_RDWR, потому что другие режимы здесь не подходят:
    //* O_WRONLY ждёт, пока FIFO откроют на чтение, и тест зависнет;
    //* O_WRONLY | O_NONBLOCK без читателя сразу завершается с ENXIO.
    //* POSIX не определяет O_RDWR для FIFO, а Linux его разрешает.
    const int fifo_fd = ::open(fifo.c_str(), O_RDWR | O_CLOEXEC);
    const int err = errno;

    otsos::utility::Fd fd(fifo_fd);

    ASSERT_TRUE(fd) << std::error_code(err, std::generic_category()).message();

    std::error_code ec;

    auto elf_file = ElfFile::create(fifo, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}

//* open на файле UNIX-сокета всегда завершается с ENXIO:
//* к сокету подключаются через connect, а не open (man 2 open)
TEST_F(ElfFileCreateTest, ReportsSocket)
{
    const fs::path socket = path_to_root / "socket";

    ASSERT_NO_FATAL_FAILURE(create_socket_file(socket));

    std::error_code ec;

    auto elf_file = ElfFile::create(socket, ec);

    EXPECT_EQ(ec, std::make_error_code(no_such_device_or_address)) << ec.message();
    EXPECT_FALSE(elf_file.has_value());
}
