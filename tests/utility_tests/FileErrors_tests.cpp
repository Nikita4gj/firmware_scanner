#include <binoriq/utility/FileErrors.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <string>
#include <vector>
#include <array>
#include <set>

namespace {
    using binoriq::utility::FileErrors;
    using binoriq::utility::file_category;

    //* Все значения FileErrors: новое значение добавляется и сюда
    constexpr std::array ALL_ERRORS = {
        FileErrors::file_too_short,
        FileErrors::buffer_too_small,
        FileErrors::file_too_large
    };
}

TEST(FileErrorsTest, CategoryName)
{
    EXPECT_STREQ(file_category().name(), "binoriq.file");
}

TEST(FileErrorsTest, ConvertsToCodeInOwnCategory)
{
    for(const FileErrors err : ALL_ERRORS)
    {
        //* Неявное преобразование: через is_error_code_enum и make_error_code по ADL
        const std::error_code ec = err;

        EXPECT_EQ(ec, std::error_code(static_cast<int>(err), file_category()));
    }
}

TEST(FileErrorsTest, EveryValueIsError)
{
    for(const FileErrors err : ALL_ERRORS)
    {
        const std::error_code ec = err;

        EXPECT_TRUE(ec) << ec << ": значение 0 у error_code означает «ошибки нет»";
    }
}

TEST(FileErrorsTest, EveryValueHasOwnMessage)
{
    //* 0 не входит в FileErrors, поэтому получает общий текст для неизвестных значений
    const std::string unknown = file_category().message(0);

    std::vector<std::string> messages;

    for(const FileErrors err : ALL_ERRORS)
        messages.emplace_back(file_category().message(static_cast<int>(err)));

    EXPECT_THAT(messages, ::testing::Each(::testing::Ne(unknown)));
    EXPECT_EQ(std::set(messages.begin(), messages.end()).size(), messages.size())
        << "Тексты повторяются: " << ::testing::PrintToString(messages);
}
