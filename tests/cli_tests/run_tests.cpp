#include <binoriq/cli/run.hpp>
#include <binoriq/version.hpp>
#include <helpers/elf_magic.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <sys/types.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <streambuf>
#include <sstream>
#include <ostream>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::cli::run;

    using binoriq::version;
    using std::errc;

    //* Буфер, в который нельзя записать ни байта: любая запись в поток на нём
    //* заканчивается badbit
    class FullBuf : public std::streambuf
    {
        protected:
            int_type overflow(int_type) override
            {
                return traits_type::eof();
            }
    };

    //* Любой uid, кроме 0: проверка root смотрит только на ноль. Тесты не зависят
    //* от того, кто их запустил
    constexpr uid_t NOT_ROOT = 1000;

    class RunCliTest      : public TempDirTest      {};
    class RunCliPermsTest : public TempDirPermsTest {};
}

//* Без аргумента или с лишним - это кривой вход, строго код 2 и без JSON.
//* Здесь публичный run: число аргументов проверяется раньше root, поэтому
//* исход не зависит от того, кто запустил тесты

TEST_F(RunCliTest, ReportsWrongArgumentCount)
{
    std::ostringstream out;
    std::ostringstream err;

    for(const auto& args : { std::vector<std::string_view>{}, std::vector<std::string_view>{ "a", "b" } })
    {
        EXPECT_EQ(run(args, out, err), 2);
        EXPECT_THAT(out.str(), ::testing::IsEmpty());
        EXPECT_THAT(err.str(), ::testing::Not(::testing::IsEmpty()));
    }
}

//* Пустой путь тоже кривой вход: код 2 до обхода, а не исключение из escape

TEST_F(RunCliTest, ReportsEmptyArgument)
{
    std::ostringstream out;
    std::ostringstream err;

    const std::vector<std::string_view> args = { "" };

    EXPECT_EQ(run(args, out, err), 2);
    EXPECT_THAT(out.str(), ::testing::IsEmpty());
    EXPECT_THAT(err.str(), ::testing::Not(::testing::IsEmpty()));
}

//* От root тот же вход даёт другой вывод, ядру работать нельзя (правило 4.7).
//* Корень существует и годен для обхода, поэтому код 2 даёт именно проверка
//* root, а не «каталога нет»

TEST_F(RunCliTest, ReportsRoot)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));

    std::ostringstream out;
    std::ostringstream err;

    const std::string root = (path_to_root / "rootfs").string();

    const std::vector<std::string_view> args = { root };

    EXPECT_EQ(binoriq::cli::detail::run(args, out, err, 0), 2);
    EXPECT_THAT(out.str(), ::testing::IsEmpty());
    EXPECT_THAT(err.str(), ::testing::HasSubstr("root"));
}

//* Отсутствующий каталог: тоже код 2, JSON не выводится

TEST_F(RunCliTest, ReportsMissingRoot)
{
    std::ostringstream out;
    std::ostringstream err;

    const std::string missing = (path_to_root / "nowhere").string();

    const std::vector<std::string_view> args = { missing };

    EXPECT_EQ(binoriq::cli::detail::run(args, out, err, NOT_ROOT), 2);
    EXPECT_THAT(out.str(), ::testing::IsEmpty());
    EXPECT_THAT(err.str(), ::testing::Not(::testing::IsEmpty()));
}

//* ok: чистое дерево, JSON в out ровно одной строкой и код 0

TEST_F(RunCliTest, PrintsJsonForOkTree)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root   / "rootfs" / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "top.txt"));

    std::ostringstream out;
    std::ostringstream err;

    const std::string root = (path_to_root / "rootfs").string();

    const std::vector<std::string_view> args = { root };

    EXPECT_EQ(binoriq::cli::detail::run(args, out, err, NOT_ROOT), 0);
    EXPECT_THAT(err.str(), ::testing::IsEmpty());

    EXPECT_EQ(out.str(), R"json({"components":[],"file_errors":[],"input":{"path":")json"
                            + std::string(root) +
                            R"json("},"scanner":{"name":"binoriq","version":")json"
                            + std::string(version()) +
                            R"json("},"schema_version":"0.2.1","stats":{"elf_files":1,"files_seen":2,"files_with_errors":0},"status":"ok"}
)json");
}

//* partial: закрытый каталог даёт file_errors, JSON в stdout сохраняется, код 1

TEST_F(RunCliPermsTest, PrintsJsonForPartialTree)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "top.txt"));
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs" / "secret"));
    ASSERT_NO_FATAL_FAILURE(set_perms(path_to_root / "rootfs" / "secret", fs::perms::none));

    std::ostringstream out;
    std::ostringstream err;

    const std::string root = (path_to_root / "rootfs").string();

    const std::vector<std::string_view> args = { root };

    EXPECT_EQ(binoriq::cli::detail::run(args, out, err, NOT_ROOT), 1);
    EXPECT_THAT(out.str(), ::testing::HasSubstr(R"json("status":"partial")json"));
    EXPECT_THAT(out.str(), ::testing::HasSubstr(R"json("files_with_errors":1)json"));

    //* Правило 6: подробности ошибки идут в stderr, путь и текст ОС
    const std::string details = "secret: " + std::make_error_code(errc::permission_denied).message();

    EXPECT_THAT(err.str(), ::testing::HasSubstr(details));
}

//* Исключение внутри ядра: код 3 и причина в stderr. Здесь его даёт поток вывода,
//* который не принимает запись и настроен бросать на badbit

TEST_F(RunCliTest, ReportsInternalError)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs"));

    FullBuf            full;
    std::ostream       out(&full);
    std::ostringstream err;

    out.exceptions(std::ios::badbit);

    const std::string root = (path_to_root / "rootfs").string();

    const std::vector<std::string_view> args = { root };

    EXPECT_EQ(binoriq::cli::detail::run(args, out, err, NOT_ROOT), 3);
    EXPECT_THAT(err.str(), ::testing::Not(::testing::IsEmpty()));
}
