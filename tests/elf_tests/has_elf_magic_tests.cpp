#include <binoriq/elf/has_elf_magic.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <filesystem>
#include <array>
#include <cstddef>

//* У has_elf_magic три исхода, имена тестов называют исход:
//* Accepts: true и чистый ec, магия на месте;
//* Rejects: false и чистый ec, файл открыт, но это не ELF;
//* Reports: false и ошибка в ec, файл не открылся или не прочитался

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::elf::has_elf_magic;

    using std::errc;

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

    class HasElfMagicTest : public TempDirTest {};
}

//* ELF-файлы по правилу 7: начинаются с 7F 45 4C 46

TEST_F(HasElfMagicTest, AcceptsMagicOnly)
{
    const fs::path path = path_to_root / "elf_head";

    ASSERT_NO_FATAL_FAILURE(create_file(path, ELF_MAGIC));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(is_elf) << "магия 7F 45 4C 46 должна опознаваться";
}

TEST_F(HasElfMagicTest, AcceptsMagicBeyondHead)
{
    const fs::path path = path_to_root / "elf_file";

    ASSERT_NO_FATAL_FAILURE(create_copy(BINORIQ_LIBFIXTURE, path));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(is_elf) << "libfixture.so начинается с ELF-магии";
}

//* Не ELF: короткий файл и не-магия. Это нормальный ход, ошибки не быть

TEST_F(HasElfMagicTest, RejectsEmptyFile)
{
    const fs::path path = path_to_root / "empty";

    ASSERT_NO_FATAL_FAILURE(create_file(path));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(is_elf);
}

TEST_F(HasElfMagicTest, RejectsThreeBytesOfMagic)
{
    const fs::path path = path_to_root / "elf_cut";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::span(ELF_MAGIC).first(3)));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(is_elf);
}

TEST_F(HasElfMagicTest, RejectsBrokenMagic)
{
    const fs::path path = path_to_root / "not_elf";

    ASSERT_NO_FATAL_FAILURE(create_magic_replaced(path));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(is_elf);
}

//* Канал не обычный файл: он отсекается по типу из fstat и не читается. Исход
//* тот же, что у эталона, где чтение даёт конец файла или EAGAIN: не ELF и не ошибка

TEST_F(HasElfMagicTest, RejectsFifoWithoutWriter)
{
    const fs::path path = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(path));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(is_elf);
}

//* Каталог открывается на чтение без ошибки, is_a_directory ставится по типу из fstat

TEST_F(HasElfMagicTest, ReportsDirectory)
{
    const fs::path path = path_to_root / "directory";

    ASSERT_NO_FATAL_FAILURE(create_dir(path));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_EQ(ec, errc::is_a_directory) << ec.message();
    EXPECT_FALSE(is_elf);
}

//* Ссылки не читаются никогда, даже последний компонент (правило 4.8)

TEST_F(HasElfMagicTest, ReportsSymlinkAtFinalComponent)
{
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "target", ELF_MAGIC));

    ASSERT_NO_THROW(fs::create_symlink("target", path_to_root / "link"));

    std::error_code ec;

    const bool is_elf = has_elf_magic(path_to_root / "link", ec);

    EXPECT_EQ(ec, errc::too_many_symbolic_link_levels) << ec.message();
    EXPECT_FALSE(is_elf);
}

//* Отсутствующий файл: ошибка открытия

TEST_F(HasElfMagicTest, ReportsMissingFile)
{
    const fs::path path = path_to_root / "missing";

    std::error_code ec;

    const bool is_elf = has_elf_magic(path, ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_FALSE(is_elf);
}

