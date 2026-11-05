#pragma once

#include <string_view>
#include <optional>
#include <cstddef>
#include <string>
#include <vector>

//* Экранирование строк из прошивки (docs/output-schema/rules.md, правило 3)
//* и обрезка match по целым единицам (правило 5)
namespace binoriq::report {
    //* Предельная длина match в символах (кодовых точках) готовой строки
    inline constexpr std::size_t MATCH_LIMIT = 512;

    //* Самая длинная единица готовой строки в символах. Правильная кодовая точка
    //* идёт как есть и занимает 1 символ, сколько бы байт в ней ни было. \xNN
    //* получают только невалидный байт, backslash и управляющие символы (1 байт,
    //* 4 символа), U+0085 (2 байта, 8) и U+2028, U+2029 (3 байта, 12)
    inline constexpr std::size_t MAX_UNIT_LENGTH = 12;

    //* Готовый match. match_truncated в выводе пишется только со значением true,
    //* «не обрезано» записывается отсутствием поля (правило 5)
    struct Match
    {
        std::string text;
        bool        truncated;

        bool operator==(const Match&) const noexcept = default;
    };

    //* Невалидные байты UTF-8, backslash, управляющие символы и разделители строк
    //* U+0085, U+2028, U+2029 записываются как \xNN, остальное как есть.
    //* raw не пустой: все поля, которые проходят через escape (path, input.path, match),
    //* по схеме непустые, поэтому пустая строка здесь означает ошибку вызывающего.
    //* На неё бросается std::logic_error
    [[nodiscard]] std::string escape(std::string_view raw);

    //* Экранирует и не даёт строке вырасти дальше limit. Экранированная запись
    //* `\xNN` не разрывается: в обрезанной строке её половинок не бывает.
    //* raw не пустой, как у escape. limit не меньше MAX_UNIT_LENGTH, иначе первая
    //* единица может не влезть и text останется пустым вопреки minLength 1 в схеме.
    //* Нарушение любого из двух условий: std::logic_error
    [[nodiscard]] Match escape_truncated(std::string_view raw, std::size_t limit = MATCH_LIMIT);

    //* match для symbol_set: имена без повторов, каждое экранировано, по возрастанию
    //* байтов, через перевод строки. Обрезка только по целым именам: обрезанное
    //* имя было бы другой настоящей функцией. Если не влезает даже первое, оно
    //* режется по единицам, как обычный match. Пустые имена пропускаются: они ничего
    //* не доказывают, а в кривом ELF бывают. nullopt, если непустых имён нет: тогда
    //* и улики symbol_set нет. limit не меньше MAX_UNIT_LENGTH, как у escape_truncated:
    //* иначе std::logic_error
    [[nodiscard]] std::optional<Match> symbol_set_match(const std::vector<std::string>& names,
                                                        std::size_t limit = MATCH_LIMIT);
}
