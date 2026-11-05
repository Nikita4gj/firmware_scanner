#include <binoriq/report/errors.hpp>

#include <gtest/gtest.h>

#include <system_error>

namespace {
    using binoriq::report::ErrorCode;
    using binoriq::report::code_text;
    using binoriq::report::error_code;
    using binoriq::report::message;

    using std::errc;
}

//* message определяется только code, таблица из правила 6: тексты ОС и
//* парсеров в вывод не попадают, подробности — в stderr

TEST(ErrorsTest, MessagesHaveFixedTexts)
{
    EXPECT_EQ(message(ErrorCode::read_failed),        "cannot read file");
    EXPECT_EQ(message(ErrorCode::permission_denied),  "permission denied");
    EXPECT_EQ(message(ErrorCode::parse_failed),       "cannot parse file");
    EXPECT_EQ(message(ErrorCode::unsupported_format), "unsupported file format");
    EXPECT_EQ(message(ErrorCode::too_large),          "file is too large");
    EXPECT_EQ(message(ErrorCode::timeout),            "processing timed out");
}

//* code как в схеме, нужен для сортировки по готовым значениям (правило 2)

TEST(ErrorsTest, CodeTextsMatchSchema)
{
    EXPECT_EQ(code_text(ErrorCode::read_failed),        "read_failed");
    EXPECT_EQ(code_text(ErrorCode::permission_denied),  "permission_denied");
    EXPECT_EQ(code_text(ErrorCode::parse_failed),       "parse_failed");
    EXPECT_EQ(code_text(ErrorCode::unsupported_format), "unsupported_format");
    EXPECT_EQ(code_text(ErrorCode::too_large),          "too_large");
    EXPECT_EQ(code_text(ErrorCode::timeout),            "timeout");
}

//* Правило 4.6: код по номеру ошибки, не по тексту. PermissionError в
//* эталоне — это и EACCES, и EPERM

TEST(ErrorsTest, PermissionErrorsPermissionDenied)
{
    EXPECT_EQ(error_code(std::make_error_code(errc::permission_denied)),
              ErrorCode::permission_denied);
}

TEST(ErrorsTest, OtherErrorsReadFailed)
{
    EXPECT_EQ(error_code(std::make_error_code(errc::io_error)),               ErrorCode::read_failed);
    EXPECT_EQ(error_code(std::make_error_code(errc::no_such_file_or_directory)), ErrorCode::read_failed);
    EXPECT_EQ(error_code(std::make_error_code(errc::not_a_directory)),        ErrorCode::read_failed);
    EXPECT_EQ(error_code(std::make_error_code(errc::bad_file_descriptor)),    ErrorCode::read_failed);
}
