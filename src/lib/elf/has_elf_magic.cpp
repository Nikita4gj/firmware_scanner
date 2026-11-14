#include <binoriq/elf/has_elf_magic.hpp>
#include <binoriq/utility/file.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstring>
#include <cstdint>
#include <vector>
#include <tuple>

namespace {
    constexpr std::uint8_t ELF_MAGIC[] = {
        0x7F,
        'E',
        'L',
        'F'
    };
}

namespace binoriq::elf {
    bool has_elf_magic(const std::filesystem::path& path_to_file, std::error_code& ec)
    {
        const std::optional<utility::RegularFile> file = utility::open_regular_file(path_to_file, ec);

        return file.has_value() && has_elf_magic(*file, ec);
    }

    bool has_elf_magic(const utility::RegularFile& file, std::error_code& ec)
    {
        ec.clear();

        if(file.size < sizeof(ELF_MAGIC))
            return false;

        std::vector<std::uint8_t> magic(sizeof(ELF_MAGIC));

        //* Позиция после чтения не нужна: неполное чтение приходит ошибкой в ec
        std::ignore = utility::read_from_file(file.fd, magic, 0, sizeof(ELF_MAGIC), ec);

        if(ec)
            return false;

        return std::memcmp(magic.data(), ELF_MAGIC, sizeof(ELF_MAGIC)) == 0;
    }
}
