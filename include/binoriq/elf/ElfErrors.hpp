#pragma once

#include <system_error>
#include <type_traits>

namespace binoriq::elf {
    enum class ElfErrors : int
    {
        file_parse_failed = 1, //* Магия ELF на месте, но LIEF файл не разобрал или он не прошёл проверки
        file_too_large    = 2  //* Файл больше MAX_FILE_SIZE в ElfFile.cpp
    };

    [[nodiscard]] const std::error_category& elf_category()                 noexcept;
    [[nodiscard]] std::error_code            make_error_code(ElfErrors err) noexcept;
}

namespace std {
    template<>
    struct is_error_code_enum<binoriq::elf::ElfErrors> : true_type {};
}

