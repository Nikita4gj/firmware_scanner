#pragma once

#include <binoriq/report/Document.hpp>
#include <binoriq/report/errors.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

//* Обход, ELF по магии и stats — то же, что scan в reference/src/binoriq_ref/scan.py
//* (docs/output-schema/rules.md, правило 7)
namespace binoriq::report {
    //* Ошибка на путь файла или каталога. path относительный, сырой — экранирует
    //* build_document, поэтому сортировка и повторы здесь снимаются по нему
    struct ScanError
    {
        std::string path;
        ErrorCode   code;

        bool operator==(const ScanError&) const = default;
    };

    struct ScanResult
    {
        std::vector<std::string> files;   //* Относительные, сырые, по байтам, как у report_paths
        std::vector<std::string> elf;     //* Путь ELF-файла начинается с 7F 45 4C 46, по байтам
        std::vector<ScanError>   errors;  //* Ошибки обхода и чтения вместе, по (path, code), без повторов

        Stats stats;

        bool operator==(const ScanResult&) const = default;
    };

    //* nullopt с ошибкой в ec: проблема с корнем — эталонный скан уносится наружу
    //* OSError, это код 2, документ не собирается. Не ELF это не ошибка: false без ec
    [[nodiscard]] std::optional<ScanResult> scan(const std::filesystem::path& root, std::error_code& ec);
}
