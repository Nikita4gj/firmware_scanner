#pragma once

#include <system_error>
#include <string_view>

//* Коды ошибок вывода: правила 4.6 и 6 в docs/output-schema/rules.md
namespace binoriq::report {
    enum class ErrorCode
    {
        read_failed,
        permission_denied,
        parse_failed,
        unsupported_format,
        too_large,
        timeout
    };

    //* code как в схеме, для сортировки массивов по готовым значениям (правило 2)
    [[nodiscard]] std::string_view code_text(ErrorCode code) noexcept;

    //* message определяется только code: текстов от ОС и парсеров в выводе нет,
    //* подробности идут в stderr
    [[nodiscard]] std::string_view message(ErrorCode code) noexcept;

    //* Правило 4.6: по номеру ошибки ОС, а не по тексту. EACCES и EPERM - это
    //* permission_denied, всё остальное read_failed. Для ошибок обхода и чтения,
    //* коды парсеров приходят с ними уже готовыми
    [[nodiscard]] ErrorCode error_code(const std::error_code& ec) noexcept;
}
