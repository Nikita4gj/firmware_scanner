#pragma once

#include <binoriq/report/errors.hpp>
#include <binoriq/report/escape.hpp>

#include <string_view>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

//* Модель вывода по схеме 0.2.1 (docs/output-schema/schema.json). Поля как в
//* схеме, без того, что она не принимает. Строки из прошивки хранятся уже
//* экранированными (правило 3); message к FileError не хранится, он выводится
//* из кода (правило 6). Каждое необязательное поле записывается ровно одним
//* способом: version/version_range, offset, signature_id, match_truncated.
//* linkage до M5 не выводится (rules.md, правило 5), в модели его пока нет
namespace binoriq::report {
    //* Версия схемы: платформа сверяет её со своей
    inline constexpr std::string_view SCHEMA_VERSION{"0.2.1"};
    enum class Status
    {
        ok,      //* Всё разобрали, код возврата 0
        partial  //* Есть file_errors, код возврата 1
    };

    enum class Layer
    {
        l1,
        l2,
        l3,
        l4
    };

    enum class Confidence
    {
        high,
        medium,
        low
    };

    enum class MatchKind
    {
        opkg_record,
        version_string,
        soname,
        needed,
        symbol_set
    };

    struct Evidence
    {
        Layer                        layer;
        MatchKind                    kind;
        std::string                  path;      //* Внутри input.path, экранированный
        std::optional<std::uint64_t> offset;    //* У symbol_set его нет
        Match                        match;      //* text + признак обрезки (правило 5)
        std::optional<std::string>   signature_id;  //* у L1/L3 его нет

        bool operator==(const Evidence&) const = default;
    };

    struct VersionRange
    {
        std::string min;
        std::string max;

        bool operator==(const VersionRange&) const = default;
    };

    struct Component
    {
        std::string                 id;           //* name@version, name@min..max, или name@?
        std::string                 name;
        std::optional<std::string>  version;
        std::optional<VersionRange> version_range;  //* Только одно из пары задано

        //* Слой — тот, который принял итог, его первое доказательство (правило 2)
        Layer                 layer;
        Confidence            confidence;
        std::vector<Evidence> evidence;

        bool operator==(const Component&) const = default;
    };

    struct FileError
    {
        std::string path;      //* Относительный экранированный, включая каталоги
        ErrorCode   code;      //* message выводится из него

        bool operator==(const FileError&) const = default;
    };

    struct Stats
    {
        std::uint64_t files_seen;
        std::uint64_t elf_files;
        std::uint64_t files_with_errors;

        bool operator==(const Stats&) const = default;
    };

    struct Document
    {
        std::string             scanner_name = "binoriq";  //* const в схеме: имя не меняется
        std::string             scanner_version;
        std::string             input;       //* Каталог, как его передали ядру

        Status                  status;
        Stats                   stats;

        std::vector<Component>  components;  //* По id, без дублей (правило 2)
        std::vector<FileError>  file_errors; //* По (path, code) без дублей, готовый порядок

        bool operator==(const Document&) const = default;
    };
}
