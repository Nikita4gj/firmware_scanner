#pragma once

#include <system_error>
#include <string_view>
#include <type_traits>

//* Коды ошибок вывода: правила 4.6 и 6 в docs/output-schema/rules.md
namespace binoriq::report {
    enum class ReportErrors : int
    {
        read_failed        = 1,
        permission_denied  = 2,
        parse_failed       = 3,
        unsupported_format = 4,
        too_large          = 5,
        timeout            = 6
    };

    //* Трейт is_error_condition_enum объявлен ниже, is_error_code_enum — нет:
    //* с двумя сразу `ec == ReportErrors::x` становится неоднозначным
    [[nodiscard]] const std::error_category& report_category()                      noexcept;
    [[nodiscard]] std::error_code            make_error_code(ReportErrors err)      noexcept;
    [[nodiscard]] std::error_condition       make_error_condition(ReportErrors err) noexcept;

    //* Класс ошибки для любого кода: ОС, FileErrors, ElfErrors или наш собственный.
    //* ec должен содержать ошибку: на пустой бросается std::logic_error, и в release
    //* тоже, иначе в отчёт молча ушёл бы read_failed для файла без ошибки
    [[nodiscard]] ReportErrors               to_report_error(const std::error_code& ec);

    //* code как в схеме, для сортировки массивов по готовым значениям (правило 2)
    [[nodiscard]] std::string_view           code_text(ReportErrors code)           noexcept;
}

namespace std {
    template<>
    struct is_error_condition_enum<binoriq::report::ReportErrors> : true_type {};
}
