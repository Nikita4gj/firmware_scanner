#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/elf/ElfErrors.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <system_error>
#include <type_traits>
#include <stdexcept>
#include <string>
#include <array>
#include <tuple>

namespace {
    using binoriq::report::ReportErrors;
    using binoriq::report::report_category;
    using binoriq::report::make_error_code;
    using binoriq::report::code_text;
    using binoriq::report::to_report_error;
    using binoriq::elf::ElfErrors;
    using binoriq::utility::FileErrors;

    //* Все значения ReportErrors: новое значение добавляется и сюда
    constexpr std::array ALL_ERRORS = {
        ReportErrors::read_failed,
        ReportErrors::permission_denied,
        ReportErrors::parse_failed,
        ReportErrors::unsupported_format,
        ReportErrors::too_large,
        ReportErrors::timeout
    };
}

TEST(ReportErrorsTest, CategoryName)
{
    EXPECT_STREQ(report_category().name(), "binoriq.report");
}

TEST(ReportErrorsTest, ConvertsToConditionInOwnCategory)
{
    for(const ReportErrors err : ALL_ERRORS)
    {
        //* Неявное преобразование: через is_error_condition_enum и make_error_condition по ADL
        const std::error_condition condition = err;

        EXPECT_EQ(condition, std::error_condition(static_cast<int>(err), report_category()));
    }
}

TEST(ReportErrorsTest, EveryValueIsError)
{
    for(const ReportErrors err : ALL_ERRORS)
    {
        const std::error_condition condition = err;

        EXPECT_TRUE(condition) << condition.message() << ": значение 0 у error_condition означает «ошибки нет»";
    }
}

//* Правило 6: message определяется только code, тексты фиксированные

TEST(ReportErrorsTest, MessagesMatchRules)
{
    //* Текст берётся через стандартный интерфейс: error_code знает свою категорию
    const auto message = [](ReportErrors err)
    {
        return make_error_code(err).message();
    };

    EXPECT_EQ(message(ReportErrors::read_failed),        "cannot read file");
    EXPECT_EQ(message(ReportErrors::permission_denied),  "permission denied");
    EXPECT_EQ(message(ReportErrors::parse_failed),       "cannot parse file");
    EXPECT_EQ(message(ReportErrors::unsupported_format), "unsupported file format");
    EXPECT_EQ(message(ReportErrors::too_large),          "file is too large");
    EXPECT_EQ(message(ReportErrors::timeout),            "processing timed out");
}

//* code как в схеме: из него собирается поле code и по нему сортируются
//* ошибки (правило 2)

TEST(ReportErrorsTest, CodeTextsMatchSchema)
{
    EXPECT_EQ(code_text(ReportErrors::read_failed),        "read_failed");
    EXPECT_EQ(code_text(ReportErrors::permission_denied),  "permission_denied");
    EXPECT_EQ(code_text(ReportErrors::parse_failed),       "parse_failed");
    EXPECT_EQ(code_text(ReportErrors::unsupported_format), "unsupported_format");
    EXPECT_EQ(code_text(ReportErrors::too_large),          "too_large");
    EXPECT_EQ(code_text(ReportErrors::timeout),            "timeout");
}

//* make_error_code есть, но is_error_code_enum нет: в error_code ReportErrors
//* переходит только явным вызовом, иначе `ec == ReportErrors::x` стал бы
//* неоднозначным. Со специализацией is_error_code_enum у error_code появляется
//* неявный конструктор из ReportErrors, и is_convertible_v становится true

TEST(ReportErrorsTest, MakeErrorCodeIsExplicit)
{
    EXPECT_FALSE((std::is_convertible_v<ReportErrors, std::error_code>))
        << "ReportErrors неявно превращается в error_code";

    for(const ReportErrors err : ALL_ERRORS)
    {
        const std::error_code ec = make_error_code(err);

        EXPECT_EQ(ec, std::error_code(static_cast<int>(err), report_category()));
    }
}

//* to_report_error даёт ту же классификацию, что и equivalent, но результатом,
//* поэтому проверяется отдельно

TEST(ReportErrorsTest, ToReportErrorKeepsOwnCategory)
{
    for(const ReportErrors err : ALL_ERRORS)
        EXPECT_EQ(to_report_error(make_error_code(err)), err) << code_text(err);
}

TEST(ReportErrorsTest, ToReportErrorMapsForeignCodes)
{
    EXPECT_EQ(to_report_error(std::make_error_code(std::errc::permission_denied)),
              ReportErrors::permission_denied);
    EXPECT_EQ(to_report_error(std::make_error_code(std::errc::operation_not_permitted)),
              ReportErrors::permission_denied);
    EXPECT_EQ(to_report_error(std::make_error_code(std::errc::io_error)),
              ReportErrors::read_failed);
    EXPECT_EQ(to_report_error(ElfErrors::file_parse_failed),
              ReportErrors::parse_failed);
    EXPECT_EQ(to_report_error(ElfErrors::file_too_large),
              ReportErrors::too_large);
}

TEST(ReportErrorsTest, ToReportErrorThrowsOnEmptyErrorCode)
{
    const std::error_code empty_ec;

    EXPECT_THROW({ std::ignore = to_report_error(empty_ec); }, std::logic_error);
}

//* Правило 4.6: EACCES и EPERM — это permission_denied, и ни в read_failed,
//* ни в особые классы они не попадают

TEST(ReportErrorsTest, EquivalentPermissionDenied)
{
    const std::error_code eacces = std::make_error_code(std::errc::permission_denied);
    const std::error_code eperm  = std::make_error_code(std::errc::operation_not_permitted);

    EXPECT_EQ(eacces, ReportErrors::permission_denied) << eacces;
    EXPECT_EQ(eperm, ReportErrors::permission_denied) << eperm;
    EXPECT_NE(eacces, ReportErrors::read_failed) << "нет прав не должно попадать в read_failed";
    EXPECT_NE(eperm, ReportErrors::read_failed) << "нет прав не должно попадать в read_failed";
}

//* Всё остальное от ОС — read_failed

TEST(ReportErrorsTest, EquivalentReadFailed)
{
    const std::array codes = {
        std::make_error_code(std::errc::io_error),
        std::make_error_code(std::errc::no_such_file_or_directory),
        std::make_error_code(std::errc::not_a_directory),
        std::make_error_code(std::errc::is_a_directory),
        std::make_error_code(std::errc::too_many_symbolic_link_levels),
        std::error_code(FileErrors::file_too_short)
    };

    for(const std::error_code& ec : codes)
        EXPECT_EQ(ec, ReportErrors::read_failed) << ec;
}

TEST(ReportErrorsTest, EquivalentEmptyErrorCode)
{
    const std::error_code empty_ec;

    for(const ReportErrors err : ALL_ERRORS)
        EXPECT_NE(empty_ec, err) << code_text(err) << ": пустой ec не ошибка";
}

//* Коды ElfErrors переводятся в свои классы и не растворяются в read_failed

TEST(ReportErrorsTest, EquivalentFromElfErrors)
{
    const std::error_code parse = ElfErrors::file_parse_failed;
    const std::error_code large = ElfErrors::file_too_large;

    EXPECT_EQ(parse, ReportErrors::parse_failed) << parse;
    EXPECT_EQ(large, ReportErrors::too_large)    << large;
    EXPECT_NE(parse,  ReportErrors::read_failed) << "разбор не должен попадать в read_failed";
}

//* Условия не перекрываются: каждый код даёт ровно один класс

TEST(ReportErrorsTest, EquivalentIsExclusive)
{
    const std::array codes = {
        std::make_error_code(std::errc::permission_denied),
        std::make_error_code(std::errc::operation_not_permitted),
        std::make_error_code(std::errc::io_error),
        std::make_error_code(std::errc::no_such_file_or_directory),
        std::error_code(ElfErrors::file_parse_failed),
        std::error_code(ElfErrors::file_too_large),
        std::error_code(FileErrors::file_too_short)
    };

    for(const std::error_code& ec : codes)
    {
        std::size_t matches = 0;

        for(const ReportErrors err : ALL_ERRORS)
            if(ec == err)
                ++matches;

        EXPECT_EQ(matches, 1u) << ec << ": ровно одно условие";
    }
}

//* Коды без производителя не совпадают ни с чем: ни с ошибкой ОС, ни с ElfErrors

TEST(ReportErrorsTest, NeverEquivalentWithoutProducer)
{
    const std::error_code io_error = std::make_error_code(std::errc::io_error);
    const std::error_code parse    = ElfErrors::file_parse_failed;

    EXPECT_NE(io_error, ReportErrors::unsupported_format);
    EXPECT_NE(io_error, ReportErrors::timeout);
    EXPECT_NE(parse, ReportErrors::unsupported_format);
    EXPECT_NE(parse, ReportErrors::timeout);
}

//* Код своей категории совпадает со своим условием: дефолтная проверка
//* «та же категория и то же значение» остаётся рабочей

TEST(ReportErrorsTest, OwnCategoryMatchesItself)
{
    for(const ReportErrors err : ALL_ERRORS)
    {
        const std::error_code own(static_cast<int>(err), report_category());

        EXPECT_EQ(own, err) << own;
    }
}
