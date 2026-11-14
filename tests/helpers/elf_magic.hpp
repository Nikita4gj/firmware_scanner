#pragma once

#include <cstddef>
#include <array>

namespace binoriq::test {
    //* Первые 4 байта ELF по правилу 7 (docs/output-schema/rules.md). Своя копия,
    //* а не константа библиотеки: тесты сверяют код с правилом, а не с самим собой
    inline constexpr std::array<std::byte, 4> ELF_MAGIC = {
        std::byte{0x7F},
        std::byte{'E'},
        std::byte{'L'},
        std::byte{'F'}
    };
}
