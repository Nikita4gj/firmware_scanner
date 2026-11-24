#pragma once

#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/layers/Layer.hpp>

#include <string_view>
#include <optional>
#include <cstdint>
#include <variant>
#include <string>
#include <vector>

//* Модель вывода по схеме 0.2.1 (docs/output-schema/schema.json). Поля несут
//* то, что требует схема, но вложенность может отличаться от JSON: например,
//* Match вместо пары match и match_truncated. Строки из прошивки хранятся уже
//* экранированными (правило 3); message к FileError не хранится, он выводится
//* из кода (правило 6). Каждое необязательное поле записывается ровно одним
//* способом: version/version_range, offset, signature_id, match_truncated.
//* linkage до M5 не выводится (rules.md, правило 5), поэтому в модели его нет
namespace binoriq::report {
    enum class Status : int
    {
        ok      = 0,      //* Всё разобрали, код возврата 0
        partial = 1  //* Есть file_errors, код возврата 1
    };

    [[nodiscard]] std::string_view status_text(Status status) noexcept;

    using binoriq::layers::Layer;

    [[nodiscard]] std::string_view layer_text(Layer layer) noexcept;

    enum class Confidence : int
    {
        high   = 1,
        medium = 2,
        low    = 3
    };

    [[nodiscard]] std::string_view confidence_text(Confidence confidence) noexcept;

    enum class MatchKind : int
    {
        opkg_record    = 1,
        apk_record     = 2,
        version_string = 3,
        soname         = 4,
        needed         = 5,
        symbol_set     = 6
    };

    [[nodiscard]] std::string_view kind_text(MatchKind kind) noexcept;

    struct Evidence
    {
        Layer                        layer;
        MatchKind                    kind;
        std::string                  path;          //* Внутри input.path, экранированный
        std::optional<std::uint64_t> offset;        //* У symbol_set его нет
        Match                        match;         //* text и признак обрезки (правило 5)
        std::optional<std::string>   signature_id;  //* У L1 и L3 его нет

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
        using empty_version_t = std::monostate;
        using version_t       = std::string;
        using version_range_t = VersionRange;

        //* Ключ компонента: «имя@версия», «имя@мин..макс» или «имя@?», если версия
        //* неизвестна (схема, component.id). Собирается из name и version. Уникален
        //* в одном выводе, по нему сортируются components (правило 2)
        [[nodiscard]] std::string id() const;

        std::string                                               name;
        std::variant<empty_version_t, version_t, version_range_t> version;    //* monostate: версия неизвестна

        //* Слой: тот, который принял итог, его первое доказательство (правило 2)
        Layer                 layer;
        Confidence            confidence;
        std::vector<Evidence> evidence;

        bool operator==(const Component&) const = default;
    };

    struct FileError
    {
        std::string  path;     //* Относительный экранированный, включая каталоги
        ReportErrors code;     //* message выводится из него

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
        //* В схеме scanner.name задан через const: имя не меняется
        static constexpr std::string_view SCANNER_NAME   = "binoriq";
        //* Версия схемы: платформа сверяет её со своей
        static constexpr std::string_view SCHEMA_VERSION = "0.2.1";

        std::string             input;       //* Каталог, как его передали ядру

        Status                  status;
        Stats                   stats;

        std::vector<Component>  components;  //* По id, без дублей (правило 2)
        std::vector<FileError>  file_errors; //* По (path, code) без дублей, готовый порядок

        bool operator==(const Document&) const = default;
    };
}
