#include <binoriq/elf/ElfErrors.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <string>
#include <vector>
#include <array>
#include <set>

namespace {
    using binoriq::elf::elf_category;
    using binoriq::elf::ElfErrors;

    //* Все значения ElfErrors: новое значение добавляется и сюда
    constexpr std::array ALL_ERRORS = {
        ElfErrors::file_parse_failed,
        ElfErrors::file_too_large
    };
}

TEST(ElfErrorsTest, CategoryName)
{
    EXPECT_STREQ(elf_category().name(), "binoriq.elf");
}

TEST(ElfErrorsTest, ConvertsToCodeInOwnCategory)
{
    for(const ElfErrors err : ALL_ERRORS)
    {
        //* Неявное преобразование: через is_error_code_enum и make_error_code по ADL
        const std::error_code ec = err;

        EXPECT_EQ(ec, std::error_code(static_cast<int>(err), elf_category()));
    }
}

TEST(ElfErrorsTest, EveryValueIsError)
{
    for(const ElfErrors err : ALL_ERRORS)
    {
        const std::error_code ec = err;

        EXPECT_TRUE(ec) << ec << ": значение 0 у error_code означает «ошибки нет»";
    }
}

TEST(ElfErrorsTest, EveryValueHasOwnMessage)
{
    //* 0 не входит в ElfErrors, поэтому получает общий текст для неизвестных значений
    const std::string unknown = elf_category().message(0);

    std::vector<std::string> messages;

    for(const ElfErrors err : ALL_ERRORS)
        messages.emplace_back(elf_category().message(static_cast<int>(err)));

    EXPECT_THAT(messages, ::testing::Each(::testing::Ne(unknown)));
    EXPECT_EQ(std::set(messages.begin(), messages.end()).size(), messages.size())
        << "Тексты повторяются: " << ::testing::PrintToString(messages);
}
