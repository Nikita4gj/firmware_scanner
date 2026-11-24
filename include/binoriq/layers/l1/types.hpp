#pragma once

#include <string_view>
#include <optional>
#include <cstddef>
#include <string>
#include <array>

namespace binoriq::layers::l1 {
    template <std::size_t N>
    using Keys = std::array<std::string_view, N>;

    //* Значение поля записи — срез буфера файла базы, живёт не дольше него.
    //* nullopt — поля в записи нет или оно пустое
    using FieldValue = std::optional<std::string_view>;

    template <std::size_t N>
    using FieldValues = std::array<FieldValue, N>;

    using Version = std::optional<std::string>;
}
