#pragma once

#include <binoriq/layers/l1/types.hpp>

#include <string_view>
#include <optional>
#include <cstddef>
#include <array>

//* Внутреннее устройство разбора записей, снаружи L1 не используется
namespace binoriq::layers::l1::detail {
    constexpr std::string_view WHITESPACE = " \t\r\n";

    //* Обрезает пробелы, табуляции и переводы строк по краям
    [[nodiscard]] inline std::string_view trim_whitespace(std::string_view str) noexcept
    {
        const std::size_t begin = str.find_first_not_of(WHITESPACE);
        if(begin == std::string_view::npos)
            return "";

        const std::size_t end = str.find_last_not_of(WHITESPACE);

        return str.substr(begin, end - begin + 1);
    }
}

namespace binoriq::layers::l1 {
    //* Блок одной записи из базы пакетов (opkg или apk).
    //* payload: сырой срез текста записи, без пустых строк-разделителей по краям и без \r в конце.
    //* offset: байтовое смещение первого символа записи от начала файла.
    struct Block
    {
        std::string_view payload;
        std::size_t      offset;

        //* Извлекает значения полей по списку префиксов ключей из текущего блока.
        //* Сканирует блок построчно, строки-продолжения с пробелом/табом пропускаются.
        //* На каждой строке проверяет совпадение с одним из переданных ключей.
        //* Пробелы и табуляции вокруг значения ключа обрезаются.
        //*
        //* Возвращает:
        //* - массив значений в порядке переданных ключей (nullopt для отсутствующих
        //*   или состоящих только из пробелов полей);
        //* - nullopt, если любой из переданных ключей встретился в блоке более одного раза.
        template <std::size_t N>
        requires (N > 0)
        [[nodiscard]] std::optional<FieldValues<N>> extract_fields(const Keys<N>& keys) const
        {
            FieldValues<N> found_values{};
            std::array<bool, N> seen{};

            std::size_t line_start = 0;

            while(line_start < payload.size())
            {
                const std::size_t line_end = payload.find('\n', line_start);

                std::string_view line = (line_end == std::string_view::npos)
                    ? payload.substr(line_start)
                    : payload.substr(line_start, line_end - line_start);

                if(line.ends_with('\r'))
                    line.remove_suffix(1);

                line_start = (line_end == std::string_view::npos) ? payload.size() : line_end + 1;

                //* Строки-продолжения полей (Description) начинаются с пробела или таба
                if(line.starts_with(' ') || line.starts_with('\t'))
                    continue;

                for(std::size_t i = 0; i < N; ++i)
                {
                    if(!line.starts_with(keys[i]))
                        continue;

                    //* Повтор ловится по факту вхождения, а не по значению: пустое
                    //* значение хранится как nullopt и само повтор не выдало бы
                    if(seen[i])
                        return std::nullopt;

                    seen[i] = true;

                    const std::string_view key_value = binoriq::layers::l1::detail::trim_whitespace(
                        line.substr(keys[i].size()));

                    if(!key_value.empty())
                        found_values[i] = key_value;

                    break;
                }
            }

            return found_values;
        }
    };

    //* Извлекает следующий блок записи из файла базы пакетов.
    //* Файл может быть с LF или с CRLF. Пропускает пустые строки перед записью и находит её конец:
    //* пустую строку (\n\n или \n\r\n) или конец файла.
    //* cursor: текущая позиция в файле. При успешном извлечении указывает на перевод строки
    //* перед разделителем (или равен npos, если запись дошла до конца файла). Если записей
    //* больше нет или cursor >= file.size(), значение cursor не изменяется.
    //* Возвращает: Block с заполненным payload и смещением, либо nullopt при отсутствии записей.
    [[nodiscard]] std::optional<Block> next_block(std::string_view file, std::size_t& cursor);
}
