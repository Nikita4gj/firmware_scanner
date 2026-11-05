#include <binoriq/cli/run.hpp>
#include <binoriq/version.hpp>
#include <helpers/test_dir.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <unistd.h>

#include <system_error>
#include <filesystem>
#include <sstream>
#include <span>
#include <string>
#include <string_view>
#include <array>
#include <cstddef>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::cli::run;

    constexpr std::array<std::byte, 4> ELF_MAGIC = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };

    //* Аргументы run — argv без имени программы
    int run_args(const std::vector<std::string_view>& args, std::ostringstream& out, std::ostringstream& err)
    {
        return run(args, out, err);
    }
}

class RunCliTest : public TempDirTest {};

class RunCliPermsTest : public TempDirPermsTest {};

//* Без аргумента или с лишним - это кривой вход, строго код 2 и без JSON

TEST_F(RunCliTest, ReportsWrongArgumentCount)
{
    std::ostringstream out;
    std::ostringstream err;

    for(const auto& args : { std::vector<std::string_view>{}, std::vector<std::string_view>{ "a", "b" } })
    {
        EXPECT_EQ(run_args(args, out, err), 2);
        EXPECT_TRUE(out.str().empty());
        EXPECT_FALSE(err.str().empty());
    }
}

//* От root тот же вход даёт другой вывод, ядру работать нельзя (правило 4.7)

TEST_F(RunCliTest, ReportsRoot)
{
    if(::geteuid() == 0)
        GTEST_SKIP() << "запущено от root: тест ждёт обычного пользователя";

    std::ostringstream out;
    std::ostringstream err;

    EXPECT_EQ(run_args({ "anywhere" }, out, err), 2);
    EXPECT_TRUE(out.str().empty());
    EXPECT_FALSE(err.str().empty());
}

//* Отсутствующий каталог — тоже код 2, JSON не выводится

TEST_F(RunCliTest, ReportsMissingRoot)
{
    std::ostringstream out;
    std::ostringstream err;

    const std::string missing = (path_to_root / "nowhere").string();

    EXPECT_EQ(run_args({ missing }, out, err), 2);
    EXPECT_TRUE(out.str().empty());
    EXPECT_FALSE(err.str().empty());
}

//* ok: чистое дерево — JSON в out ровно одной строкой и код 0

TEST_F(RunCliTest, PrintsJsonForOkTree)
{
    ASSERT_NO_FATAL_FAILURE(create_dir(path_to_root / "rootfs" / "bin"));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "bin" / "one", ELF_MAGIC));
    ASSERT_NO_FATAL_FAILURE(create_file(path_to_root / "rootfs" / "top.txt"));

    std::ostringstream out;
    std::ostringstream err;

    const std::string root = (path_to_root / "rootfs").string();

    EXPECT_EQ(run_args({ root }, out, err), 0);
    EXPECT_TRUE(err.str().empty());

    EXPECT_EQ(out.str(), R"json({"components":[],"file_errors":[],"input":{"path":")json"
                            + std::string(root) +
                            R"json("},"scanner":{"name":"binoriq","version":")json"
                            + std::string(binoriq::version()) +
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

    EXPECT_EQ(run_args({ root }, out, err), 1);
    EXPECT_TRUE(err.str().empty());
    EXPECT_NE(out.str().find("\"status\":\"partial\""), std::string::npos);
    EXPECT_NE(out.str().find("\"files_with_errors\":1"), std::string::npos);
}
