#pragma once

#include <system_error>
#include <filesystem>

namespace binoriq::elf {
    //* ELF — файл, который начинается с 7F 45 4C 46 (docs/output-schema/rules.md, правило 7).
    //* Файл короче 4 байт — не ELF и не ошибка. Ссылку в последнем компоненте пути
    //* не открывает (O_NOFOLLOW), как в эталоне reference/src/binoriq_ref/elf.py.
    //* true: магия на месте. false и чистый ec: это не ELF (короче 4 байт или канал
    //* без данных). false и ошибка в ec: errno от open или read
    [[nodiscard]] bool has_elf_magic(const std::filesystem::path& path_to_file, std::error_code& ec);
}
