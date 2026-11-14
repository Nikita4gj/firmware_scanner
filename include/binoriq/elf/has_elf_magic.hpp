#pragma once

#include <binoriq/utility/file.hpp>

#include <system_error>
#include <filesystem>

namespace binoriq::elf {
    //* ELF по правилу 7 (docs/output-schema/rules.md): обычный файл, который
    //* начинается с 7F 45 4C 46. Проверяет уже открытый файл: 4 байта с начала
    //* через pread, позиция чтения не сдвигается.
    //* true: магия на месте. false и чистый ec: файл короче 4 байт или магия
    //* другая. false и ошибка в ec: errno от pread; FileErrors::file_too_short,
    //* если файл укоротился после fstat
    [[nodiscard]] bool has_elf_magic(const utility::RegularFile& file, std::error_code& ec);

    //* То же по пути: файл открывается через utility::open_regular_file (ссылку
    //* в конце пути не открывает, как эталон reference/src/binoriq_ref/elf.py),
    //* потом проверяется перегрузкой выше. Исходы — объединение двух контрактов:
    //* не обычный файл тоже даёт false с чистым ec, ошибки open и fstat идут в ec
    [[nodiscard]] bool has_elf_magic(const std::filesystem::path& path_to_file, std::error_code& ec);
}
