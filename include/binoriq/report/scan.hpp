#pragma once

#include <binoriq/report/Document.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

//* Обход, ELF по магии и stats: то же, что scan в reference/src/binoriq_ref/scan.py
//* (docs/output-schema/rules.md, правило 7)
namespace binoriq::report {
    //* Ошибка на путь файла или каталога. path относительный, сырой, без
    //* экранирования. ec исходный: от ОС, FileErrors или ElfErrors, в код схемы
    //* не переведён
    struct ScanError
    {
        std::string     path;
        std::error_code ec;

        bool operator==(const ScanError&) const = default;
    };

    struct ScanResult
    {
        std::vector<std::string> files;   //* Относительные, сырые, по байтам, как у report_paths
        std::vector<std::string> elf;     //* Путь ELF-файла начинается с 7F 45 4C 46, по байтам
        std::vector<ScanError>   errors;  //* Ошибки обхода и чтения вместе, по (path, ec), без повторов

        Stats stats;

        bool operator==(const ScanResult&) const = default;
    };

    //* nullopt и ошибка в ec: корня нет, это не каталог или он не читается (в
    //* эталонном scan.py это OSError). Ошибки внутри дерева идут в errors, а файл
    //* без магии ELF ошибкой не считается
    [[nodiscard]] std::optional<ScanResult> scan(const std::filesystem::path& root, std::error_code& ec);
}
