#include <binoriq/report/escape.hpp>

#include <string_view>
#include <stdexcept>
#include <optional>
#include <cstdint>
#include <utility>
#include <limits>
#include <string>
#include <vector>
#include <map>

namespace {
    using binoriq::report::Match;

    //* Правило 5: у limit из константы формат «не влезает в 512 символов»,
    //* у escape предела нет
    constexpr std::size_t NO_LIMIT = std::numeric_limits<std::size_t>::max();

    //* Строгий разбор UTF-8 по RFC 3629 (правило 3): без «длинных» записей,
    //* без суррогатов, не выше U+10FFFF. Успех: value и size. Неудача: size = 0,
    //* экранируется только первый байт, разбор продолжается со следующего
    struct Codepoint
    {
        std::uint32_t value;
        std::size_t   size;
    };

    //* raw[pos] — байт-продолжение: 0x80..0xBF и он есть
    bool tail(std::string_view raw, std::size_t pos)
    {
        if(pos >= raw.size())
            return false;

        const auto byte = static_cast<std::uint8_t>(raw[pos]);

        return 0x80 <= byte && byte <= 0xBF;
    }

    Codepoint decode(std::string_view raw)
    {
        const auto lead = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[0]));

        if(lead <= 0x7F)
            return {lead, 1};

        if(0xC2 <= lead && lead <= 0xDF)
        {
            if(!tail(raw, 1))
                return {0, 0};

            return {((lead & 0x1F) << 6) | (static_cast<std::uint8_t>(raw[1]) & 0x3F), 2};
        }

        std::uint32_t tail_min = 0x80;
        std::uint32_t tail_max = 0xBF;

        if(0xE0 <= lead && lead <= 0xEF)
        {
            if(lead == 0xE0)
                tail_min = 0xA0; //* Только не U+0800+ (U+0000..U+07FF в двух байтах)
            if(lead == 0xED)
                tail_max = 0x9F; //* Без суррогатов U+D800..U+DFFF

            if(!tail(raw, 1) || !tail(raw, 2))
                return {0, 0};

            const auto b1 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[1]));
            const auto b2 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[2]));

            if(b1 < tail_min || tail_max < b1)
                return {0, 0};

            return {((lead & 0x0F) << 12) | ((b1 & 0x3F) << 6) | (b2 & 0x3F), 3};
        }

        if(0xF0 <= lead && lead <= 0xF4)
        {
            if(lead == 0xF0)
                tail_min = 0x90; //* Только не U+10000+
            if(lead == 0xF4)
                tail_max = 0x8F; //* Не выше U+10FFFF

            if(!tail(raw, 1) || !tail(raw, 2) || !tail(raw, 3))
                return {0, 0};

            const auto b1 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[1]));
            const auto b2 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[2]));
            const auto b3 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[3]));

            if(b1 < tail_min || tail_max < b1)
                return {0, 0};

            return {((lead & 0x07) << 18) | ((b1 & 0x3F) << 12) | ((b2 & 0x3F) << 6) | (b3 & 0x3F), 4};
        }

        //* 0x80..0xBF, 0xC0, 0xC1 и 0xF5..0xFF не бывают ведущими
        return {0, 0};
    }

    //* Байт как \xNN строчными (правило 3)
    void push_byte(std::string& out, std::uint8_t byte)
    {
        static constexpr std::string_view DIGITS{"0123456789abcdef"};

        out.push_back('\\');
        out.push_back('x');
        out.push_back(DIGITS[byte >> 4]);
        out.push_back(DIGITS[byte & 0x0F]);
    }

    //* Сколько кодовых точек в готовой строке. Готовые строки все правильный
    //* UTF-8: не-UTF-8 байты уже заменены на \xNN, поэтому считаем продолжения
    std::size_t cp_count(std::string_view text)
    {
        std::size_t count = 0;

        for(const char byte : text)
            if((static_cast<std::uint8_t>(byte) & 0xC0) != 0x80)
                ++count;

        return count;
    }

    //* Собирает экранированную строку из единиц, пока суммарная длина в кодовых
    //* точках влезает в limit. Единица — целая: символ, \xNN для байта или все
    //* \xNN для разделителя строк, экранированная запись пополам не растягивается.
    //* truncated: дальше влезать перестало (правило 5).
    //* Пустой raw — ошибка вызывающего: проверка остаётся и в release, потому что
    //* без неё в вывод молча ушла бы пустая строка вопреки minLength 1 в схеме
    Match escape_limited(std::string_view raw, std::size_t limit)
    {
        if(raw.empty())
            throw std::logic_error("binoriq::report::escape: raw is empty");

        std::string out;
        std::size_t length = 0;
        std::size_t pos    = 0;

        out.reserve(raw.size());

        while(pos < raw.size())
        {
            const Codepoint cp = decode(raw.substr(pos));

            const std::size_t      unit_size = cp.size == 0 ? 1 : cp.size;
            const std::string_view unit_raw  = raw.substr(pos, unit_size);

            const bool record_hex = cp.size  == 0
                                 || cp.value == '\\'
                                 || cp.value <= 0x1F
                                 || cp.value == 0x7F
                                 || cp.value == 0x85       //* NEL, U+0085
                                 || cp.value == 0x2028     //* LINE SEPARATOR
                                 || cp.value == 0x2029;    //* PARAGRAPH SEPARATOR

            const std::size_t unit_length = record_hex ? 4 * unit_raw.size() : 1;

            if(length + unit_length > limit)
                break;

            if(record_hex)
            {
                for(const char byte : unit_raw)
                    push_byte(out, static_cast<std::uint8_t>(byte));
            }
            else
                out += unit_raw;

            length += unit_length;
            pos    += unit_size;
        }

        return { .text = std::move(out), .truncated = pos < raw.size() };
    }
}

namespace binoriq::report {
    std::string escape(std::string_view raw)
    {
        return escape_limited(raw, NO_LIMIT).text;
    }

    Match escape_truncated(std::string_view raw, std::size_t limit)
    {
        if(limit < MAX_UNIT_LENGTH)
            throw std::logic_error("binoriq::report::escape_truncated: limit is below MAX_UNIT_LENGTH");

        return escape_limited(raw, limit);
    }

    std::optional<Match> symbol_set_match(const std::vector<std::string>& names, std::size_t limit)
    {
        //* До цикла: слишком малый limit ошибочен и при пустом списке имён
        if(limit < MAX_UNIT_LENGTH)
            throw std::logic_error("binoriq::report::symbol_set_match: limit is below MAX_UNIT_LENGTH");

        //* Готовые экранированные имена, побайтово по возрастанию: у std::string
        //* порядок как unsigned char. Повторы схлопываются, первый сырой из
        //* одинаковых запоминается для обрезки целого имени
        std::map<std::string, std::string_view> first_by_escaped;

        for(const std::string& name : names)
        {
            if(name.empty())
                continue;

            first_by_escaped.emplace(escape(name), name);
        }

        std::size_t length = 0;
        std::size_t index  = 0;

        std::optional<Match> result = std::nullopt;

        for(const auto& [escaped, first_raw] : first_by_escaped)
        {
            const std::string piece        = index == 0 ? escaped : "\n" + escaped;
            const std::size_t piece_length = cp_count(piece);

            if(length + piece_length <= limit)
            {
                if(!result.has_value())
                    result.emplace();

                result->text += piece;
                length       += piece_length;
                ++index;

                continue;
            }

            if(index == 0)
                return escape_truncated(first_raw, limit);

            result->truncated = true;
            return result;
        }

        return result;
    }
}
