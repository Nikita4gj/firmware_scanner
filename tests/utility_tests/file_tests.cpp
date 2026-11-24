#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/utility/file.hpp>
#include <binoriq/utility/Fd.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <sys/stat.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>
#include <array>
#include <span>

//* Имена тестов называют исход:
//* Accepts — чистый ec: открытый Fd, RegularFile, struct stat, позиция pos + nbytes;
//* Rejects — nullopt и чистый ec: не обычный файл (только open_regular_file);
//* Reports — ошибка в ec: пустой Fd, nullopt, нулевая struct stat, позиция после прочитанного

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::utility::Fd;
    using binoriq::utility::FileErrors;
    using binoriq::utility::open_file;
    using binoriq::utility::open_regular_file;
    using binoriq::utility::get_file_stat;
    using binoriq::utility::read_from_file;

    using std::errc;

    using file_buf_t = std::vector<uint8_t>;

    constexpr int READ_FLAGS = O_RDONLY | O_CLOEXEC | O_NONBLOCK;

    //* Все байты разные: сдвиг по смещению сразу виден
    constexpr std::array<uint8_t, 16> PAYLOAD = {
        0x00, 0x01, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0A, 0x0B,
        0x0C, 0x0D, 0x0E, 0x0F
    };

    //* Байта нет в PAYLOAD: по нему видно, куда функция не писала
    constexpr uint8_t UNTOUCHED = 0xAA;

    class OpenFileTest : public TempDirTest
    {
        protected:
            //* Методы

            void SetUp() override
            {
                TempDirTest::SetUp();

                if(HasFatalFailure())
                    return;

                ASSERT_NO_FATAL_FAILURE(create_file(file));
            }

            //* Поля

            const fs::path file = path_to_root / "file";
    };

    class GetFileStatTest : public OpenFileTest
    {
        protected:
            //* Методы

            void SetUp() override
            {
                OpenFileTest::SetUp();

                if(HasFatalFailure())
                    return;

                std::error_code ec;

                fd = open_file(file, READ_FLAGS, ec);
                ASSERT_FALSE(ec) << ec.message();
            }

            //* Поля

            Fd fd;
    };

    class OpenRegularFileTest : public TempDirTest {};

    class ReadFromFileTest : public TempDirTest
    {
        protected:
            //* Методы

            void SetUp() override
            {
                TempDirTest::SetUp();

                if(HasFatalFailure())
                    return;

                ASSERT_NO_FATAL_FAILURE(create_file(file, std::as_bytes(std::span(PAYLOAD))));

                std::error_code ec;

                fd = open_file(file, READ_FLAGS, ec);
                ASSERT_FALSE(ec) << ec.message();
            }

            //* Поля

            const fs::path file = path_to_root / "file";
            Fd             fd;
    };
}

TEST_F(OpenFileTest, AcceptsOpen)
{
    std::error_code ec;

    Fd fd = open_file(file, READ_FLAGS, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(fd) << ec.message();
}

TEST_F(OpenFileTest, AcceptsOpenAndClearsStaleErrorCode)
{
    std::error_code ec = std::make_error_code(errc::permission_denied);

    Fd fd = open_file(file, READ_FLAGS, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(fd) << ec.message();
}

TEST_F(OpenFileTest, ReportsMissingFile)
{
    ASSERT_NO_THROW(fs::remove(file));

    std::error_code ec;

    Fd fd = open_file(file, READ_FLAGS, ec);

    EXPECT_EQ(ec, errc::no_such_file_or_directory) << ec.message();
    EXPECT_STREQ(ec.category().name(), "generic") << "По контракту errno лежит в generic_category";
    EXPECT_FALSE(fd) << "Fd открыт, хотя файла нет";
}

//* Размер берётся из fstat того же дескриптора

TEST_F(OpenRegularFileTest, AcceptsRegularFile)
{
    const fs::path path = path_to_root / "file";

    ASSERT_NO_FATAL_FAILURE(create_file(path, std::as_bytes(std::span(PAYLOAD))));

    std::error_code ec;

    const auto file = open_regular_file(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    ASSERT_TRUE(file.has_value()) << ec.message();
    EXPECT_TRUE(file->fd) << "Fd закрыт у принятого файла";
    EXPECT_EQ(file->size, PAYLOAD.size());
}

//* Канал без писателя: O_NONBLOCK не даёт open ждать, а по типу это не обычный файл

TEST_F(OpenRegularFileTest, RejectsFifo)
{
    const fs::path path = path_to_root / "fifo";

    ASSERT_NO_FATAL_FAILURE(create_fifo(path));

    std::error_code ec;

    const auto file = open_regular_file(path, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_FALSE(file.has_value()) << "канал принят за обычный файл";
}

//* Каталог открывается на чтение без ошибки, is_a_directory ставится по типу из fstat

TEST_F(OpenRegularFileTest, ReportsDirectory)
{
    const fs::path path = path_to_root / "directory";

    ASSERT_NO_FATAL_FAILURE(create_dir(path));

    std::error_code ec;

    const auto file = open_regular_file(path, ec);

    EXPECT_EQ(ec, errc::is_a_directory) << ec.message();
    EXPECT_FALSE(file.has_value());
}

//* O_NOFOLLOW: ссылка в последнем компоненте не открывается, даже на обычный файл

TEST_F(OpenRegularFileTest, ReportsSymlink)
{
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "target"));
    ASSERT_NO_THROW(fs::create_symlink("target", path_to_root / "link"));

    std::error_code ec;

    const auto file = open_regular_file(path_to_root / "link", ec);

    EXPECT_EQ(ec, errc::too_many_symbolic_link_levels) << ec.message();
    EXPECT_FALSE(file.has_value());
}

//* Проверяется только тип: остальные поля заполняет ядро
TEST_F(GetFileStatTest, AcceptsStat)
{
    std::error_code ec;

    const auto file_stat = get_file_stat(fd, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(S_ISREG(file_stat.st_mode)) << "st_mode = " << file_stat.st_mode;
}

TEST_F(GetFileStatTest, AcceptsStatAndClearsStaleErrorCode)
{
    std::error_code ec = std::make_error_code(errc::permission_denied);

    const auto file_stat = get_file_stat(fd, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(S_ISREG(file_stat.st_mode)) << "st_mode = " << file_stat.st_mode;
}

//* Допущение о ядре, на нём держится защита от подмены файла:
//* после remove inode живёт, пока открыт дескриптор, и st_nlink = 0
TEST_F(GetFileStatTest, AcceptsStatAfterRemove)
{
    ASSERT_NO_THROW(fs::remove(file));

    std::error_code ec;

    const auto file_stat = get_file_stat(fd, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_TRUE(S_ISREG(file_stat.st_mode)) << "st_mode = " << file_stat.st_mode;
    EXPECT_EQ(file_stat.st_nlink, 0u);
}

//* Пустой Fd: ответ без вызова fstat
TEST_F(GetFileStatTest, ReportsEmptyFd)
{
    fd.close();

    std::error_code ec;

    const auto file_stat = get_file_stat(fd, ec);

    EXPECT_EQ(ec, errc::bad_file_descriptor) << ec.message();
    EXPECT_EQ(file_stat.st_mode, 0u);
    EXPECT_EQ(file_stat.st_size, 0);
}

//* Закрытый номер проходит проверку на пустой Fd, и EBADF даёт уже fstat.
//* release сразу после вызова, иначе assert в Fd::close уронит процесс
TEST_F(GetFileStatTest, ReportsNotOpenNumber)
{
    const int number = fd.get();
    fd.close();

    Fd not_open(number);

    std::error_code ec;

    const auto file_stat = get_file_stat(not_open, ec);
    std::ignore          = not_open.release();

    EXPECT_EQ(ec, errc::bad_file_descriptor) << ec.message();
    EXPECT_EQ(file_stat.st_mode, 0u);
    EXPECT_EQ(file_stat.st_size, 0);
}

TEST_F(ReadFromFileTest, AcceptsRead)
{
    file_buf_t file_buf(PAYLOAD.size());

    std::error_code ec;

    const off_t pos = read_from_file(fd, file_buf, 0, PAYLOAD.size(), ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_EQ(pos, static_cast<off_t>(PAYLOAD.size()));
    EXPECT_THAT(file_buf, ::testing::ElementsAreArray(PAYLOAD));
}

TEST_F(ReadFromFileTest, AcceptsReadAndClearsStaleErrorCode)
{
    file_buf_t file_buf(PAYLOAD.size());

    std::error_code ec = std::make_error_code(errc::permission_denied);

    const off_t pos = read_from_file(fd, file_buf, 0, PAYLOAD.size(), ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_EQ(pos, static_cast<off_t>(PAYLOAD.size()));
    EXPECT_THAT(file_buf, ::testing::ElementsAreArray(PAYLOAD));
}

//* Байты [begin, begin + n) ложатся по тем же индексам, остальное не тронуто
TEST_F(ReadFromFileTest, AcceptsReadFromOffset)
{
    constexpr size_t begin = 8;
    constexpr size_t n     = PAYLOAD.size() - begin;

    file_buf_t file_buf(PAYLOAD.size(), UNTOUCHED);

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, static_cast<off_t>(begin), n, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_EQ(end, static_cast<off_t>(begin + n));
    EXPECT_THAT(std::span(file_buf).first(begin), ::testing::Each(UNTOUCHED));
    EXPECT_THAT(std::span(file_buf).subspan(begin, n),
                ::testing::ElementsAreArray(std::span(PAYLOAD).subspan(begin, n)));
}

//* Ничего не пишет, позиция та же
TEST_F(ReadFromFileTest, AcceptsZeroBytes)
{
    constexpr off_t  begin = 0;
    constexpr size_t n     = 0;

    file_buf_t file_buf(PAYLOAD.size(), UNTOUCHED);

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, n, ec);

    EXPECT_FALSE(ec) << ec.message();
    EXPECT_EQ(end, begin);
    EXPECT_THAT(file_buf, ::testing::Each(UNTOUCHED));
}

//* Буфер тоже пустой: Fd проверяется раньше буфера
TEST_F(ReadFromFileTest, ReportsEmptyFd)
{
    constexpr off_t begin = 8;

    file_buf_t file_buf;

    fd.close();

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, PAYLOAD.size(), ec);

    EXPECT_EQ(ec, errc::bad_file_descriptor) << ec.message();
    EXPECT_EQ(end, begin);
}

//* invalid_argument, как у pread. Буфер пустой: позиция проверяется раньше него
TEST_F(ReadFromFileTest, ReportsNegativePosition)
{
    constexpr off_t begin = -1;

    file_buf_t file_buf;

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, PAYLOAD.size(), ec);

    EXPECT_EQ(ec, errc::invalid_argument) << ec.message();
    EXPECT_EQ(end, begin);
}

TEST_F(ReadFromFileTest, ReportsBufferTooSmall)
{
    constexpr off_t  begin = 0;
    constexpr size_t n     = PAYLOAD.size();

    file_buf_t file_buf(n / 2);

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, n, ec);

    EXPECT_EQ(ec, FileErrors::buffer_too_small) << ec.message();
    EXPECT_EQ(end, begin);
}

//* pos + nbytes переполняет size_t: без проверки сумма прошла бы сравнение
//* с размером буфера, и pread писал бы за конец вектора
TEST_F(ReadFromFileTest, ReportsSizeOverflow)
{
    constexpr off_t  begin = 1;
    constexpr size_t n     = std::numeric_limits<size_t>::max();

    file_buf_t file_buf(PAYLOAD.size());

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, n, ec);

    EXPECT_EQ(ec, FileErrors::buffer_too_small) << ec.message();
    EXPECT_EQ(end, begin);
}

//* Прочитанное остаётся в буфере, позиция сразу после него
TEST_F(ReadFromFileTest, ReportsFileTooShort)
{
    constexpr off_t  begin = 0;
    constexpr size_t n     = PAYLOAD.size() + 1;

    file_buf_t file_buf(n);

    std::error_code ec;

    const off_t end = read_from_file(fd, file_buf, begin, n, ec);

    EXPECT_EQ(ec, FileErrors::file_too_short) << ec.message();
    EXPECT_EQ(end, begin + static_cast<off_t>(PAYLOAD.size()));
    EXPECT_THAT(std::span(file_buf).first(PAYLOAD.size()), ::testing::ElementsAreArray(PAYLOAD));
}
