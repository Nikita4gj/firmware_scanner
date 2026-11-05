#include <binoriq/elf/has_elf_magic.hpp>
#include <binoriq/utility/Fd.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <fstream>
#include <array>
#include <cstddef>

//* У has_elf_magic три исхода, имена тестов называют исход:
//* Accepts — true и чистый ec, магия на месте;
//* Rejects — false и чистый ec, файл открыт, но это не ELF;
//* Reports — false и ошибка в ec, файл не открылся или не прочитался

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::elf::has_elf_magic;

    using std::errc;

    constexpr std::array<std::byte, 4> ELF_MAGIC = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };

    //* Ставит два первых байта впрок, чтобы перебить магию, не сдвигая длину
    void create_magic_replaced(const fs::path& path)
    {
        const std::array<std::byte, 4> content = {
            std::byte{0xFE},
            std::byte{'X'},
            std::byte{'L'},
            std::byte{'F'}
        };

        ASSERT_NO_FATAL_FAILURE(create_file(path, content));
    }
}

class HasElfMagicTest : public TempDirTest {};

class HasElfMagicPermsTest : public TempDirPermsTest {};

//* ELF-файлы: снимок правила 7 — начинается с 7F 45 4C 46

TEST_F(HasElfMagicTest, AcceptsMagicOnly)
{
    const fs::path path = path_to_root / "elf_head";

    ASSERT_NO_FATAL_FAILURE(create_file(path, ELF_MAGIC));

    std::error_code ec;

    EXPECT_TRUE(has_elf_magic(path, ec)) << "магия 7F 45 4C 46 должна опознаваться";
    EXPECT_FALSE(ec) << ec.message();
}

TEST_F(HasElfMagicTest, AcceptsMagicBeyondHead)
{
    const fs::path path = path_to_root / "elf_file";

    ASSERT_NO_FATAL_FAILURE(create_copy(BINORIQ_LIBFIXTURE, path));

    std::error_code ec;

    EXPECT_TRUE(has_elf_magic(path, ec)) << "libfixture.so начинается с ELF-магии";
    EXPECT_FALSE(ec) << ec.message();
}

//* Не ELF: короткий файл и не-магия. Это нормальный ход, ошибки не быть

TEST_F(HasElfMagicTest, RejectsEmptyFile)
{
    const fs::path path = path_to_root / "empty";

    ASSERT_NO_FATAL_FAILURE(create_file(path));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_FALSE(ec) << ec.message();
}

TEST_F(HasElfMagicTest, RejectsThreeBytesOfMagic)
{
    const fs::path path = path_to_root / "elf_cut";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::span(ELF_MAGIC).first(3)));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_FALSE(ec) << ec.message();
}

TEST_F(HasElfMagicTest, RejectsBrokenMagic)
{
    const fs::path path = path_to_root / "not_elf";

    ASSERT_NO_FATAL_FAILURE(create_magic_replaced(path));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_FALSE(ec) << ec.message();
}

//* Правило 4.8: каналы читаются. Писателя нет, чтение отдаёт конец файла или
//* EAGAIN — оба исхода означают «не ELF и не ошибка»

TEST_F(HasElfMagicTest, RejectsFifoWithoutWriter)
{
    const fs::path path = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(path));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_FALSE(ec) << ec.message();
}

TEST_F(HasElfMagicTest, RejectsFifoWithQuietWriter)
{
    const fs::path path = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(path));

    //* O_RDWR: мы сами писатель, буфер пуст, чтение с nonblock даёт EAGAIN —
    //* тот же исход, что BlockingIOError в эталоне
    const auto fd = binoriq::utility::Fd(::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC));

    ASSERT_TRUE(fd) << errno << ": канал не открылся на запись и чтение";

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_FALSE(ec) << ec.message();
}

//* Каталог открывается, но read(2) даёт EISDIR: errno чтения — наружу в ec

TEST_F(HasElfMagicTest, ReportsDirectoryRead)
{
    const fs::path path = path_to_root / "directory";

    ASSERT_NO_FATAL_FAILURE(create_dir(path));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_EQ(ec, errc::is_a_directory) << ec.message();
}

//* Ссылки не читаются никогда, даже последний компонент (правило 4.8)

TEST_F(HasElfMagicTest, ReportsSymlinkAtFinalComponent)
{
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "target", ELF_MAGIC));

    ASSERT_NO_THROW(fs::create_symlink("target", path_to_root / "link"));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path_to_root / "link", ec));
    EXPECT_EQ(ec, errc::too_many_symbolic_link_levels) << ec.message();
}

//* Отсутствующий файл — ошибка открытия

TEST_F(HasElfMagicTest, ReportsMissingFile)
{
    const fs::path path = path_to_root / "missing";

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
}

//* Права доступа: закрытый на чтение файл не открывается, это ошибка файла

TEST_F(HasElfMagicPermsTest, ReportsNoReadPermission)
{
    const fs::path path = path_to_root / "no_perm";

    ASSERT_NO_FATAL_FAILURE(create_file(path, ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(set_perms(path, fs::perms::none));

    std::error_code ec;

    EXPECT_FALSE(has_elf_magic(path, ec));
    EXPECT_EQ(ec, errc::permission_denied) << ec.message();
}
