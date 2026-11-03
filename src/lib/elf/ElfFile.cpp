#include <binoriq/elf/ElfErrors.hpp>
#include <binoriq/utility/file.hpp>
#include <binoriq/elf/ElfFile.hpp>
#include <binoriq/utility/Fd.hpp>

#include <LIEF/BinaryStream/VectorStream.hpp>
#include <LIEF/ELF/DynamicSharedObject.hpp>
#include <LIEF/ELF/SymbolVersionAux.hpp>
#include <LIEF/ELF/SymbolVersion.hpp>
#include <LIEF/ELF/ParserConfig.hpp>
#include <LIEF/ELF/Parser.hpp>
#include <LIEF/ELF/Binary.hpp>
#include <LIEF/ELF/Symbol.hpp>
#include <LIEF/logging.hpp>

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <string>
#include <memory>
#include <vector>

namespace {
    namespace fs   = std::filesystem;
    namespace lief = LIEF::ELF;

    constexpr uint8_t ELF_MAGIC[] = {
        0x7F,
        'E',
        'L',
        'F'
    };

    constexpr size_t MAX_FILE_SIZE = 1 << 29; //* 512 МиБ

    bool read_elf_file(const fs::path& path_to_elf, std::vector<uint8_t>& file_buf, std::error_code& ec)
    {
        ec.clear();
        file_buf.clear();

        constexpr int flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW;

        auto fd = binoriq::utility::open_file(path_to_elf, flags, ec);

        if(!fd)
            return false;

        const auto file_stat = binoriq::utility::get_file_stat(fd, ec);

        if(ec)
            return false;

        if(S_ISDIR(file_stat.st_mode))
        {
            ec = std::make_error_code(std::errc::is_a_directory);
            return false;
        }

        if(!S_ISREG(file_stat.st_mode))
            return false;

        const size_t file_size = static_cast<size_t>(file_stat.st_size);

        if(file_size < sizeof(ELF_MAGIC))
            return false;

        file_buf.resize(sizeof(ELF_MAGIC));

        off_t pos = binoriq::utility::read_from_file(fd, file_buf, 0, sizeof(ELF_MAGIC), ec);

        if(ec)
            return false;

        if(::memcmp(file_buf.data(), ELF_MAGIC, sizeof(ELF_MAGIC)) != 0)
            return false;

        if(file_size > MAX_FILE_SIZE)
        {
            ec = binoriq::elf::ElfErrors::file_too_large;
            return false;
        }

        file_buf.resize(file_size);

        pos = binoriq::utility::read_from_file(fd, file_buf, pos, file_size - static_cast<size_t>(pos), ec);

        if(ec)
            return false;

        return true;
    }

    bool check_valid_elf_header(const lief::Binary& elf_binary)
    {
        return elf_binary.type() != lief::Header::CLASS::NONE;
    }

    bool check_program_header_count(const lief::Binary& elf_binary)
    {
        return elf_binary.segments().size() == elf_binary.header().numberof_segments();
    }

    bool check_dynamic_entries(const lief::Binary& elf_binary)
    {
        return !(elf_binary.has(lief::Segment::TYPE::DYNAMIC) && elf_binary.dynamic_entries().empty());
    }
}

namespace binoriq::elf {
    ElfFile::ElfFile(fs::path path_to_elf, [[maybe_unused]] SecretToken token) noexcept
            : path_to_elf_(std::move(path_to_elf)), soname_{NO_SONAME} {}

    std::optional<ElfFile> ElfFile::create(fs::path path_to_elf, std::error_code& ec)
    {
        ec.clear();

        std::vector<uint8_t> file_buf;

        if(!read_elf_file(path_to_elf, file_buf, ec))
            return {};

        static const lief::ParserConfig parser_conf = lief::ParserConfig
        {
            .parse_relocations     = false,
            .parse_dyn_symbols     = true ,
            .parse_symtab_symbols  = false,
            .parse_symbol_versions = true ,
            .parse_notes           = false,
            .parse_overlay         = false
        };

        //* Логи LIEF настраиваются на весь процесс, поэтому выключаются один раз
        [[maybe_unused]] static const bool lief_logging_disabled = []
        {
            LIEF::logging::disable();
            return true;
        }();

        auto stream = std::make_unique<LIEF::VectorStream>(std::move(file_buf));

        std::unique_ptr<const lief::Binary> elf_binary = lief::Parser::parse(std::move(stream), parser_conf);

        //* В LIEF 1.0.0 nullptr бывает только при пустом потоке или неверной магии, и то и другое
        //* отсечено выше. Проверка остаётся на случай, если новая версия LIEF начнёт отказывать сама
        if(elf_binary == nullptr)
        {
            ec = ElfErrors::file_parse_failed;
            return {};
        }

        if(!check_valid_elf_header    (*elf_binary) ||
           !check_program_header_count(*elf_binary) ||
           !check_dynamic_entries     (*elf_binary)
        )
        {
            ec = ElfErrors::file_parse_failed;
            return {};
        }

        ElfFile elf{std::move(path_to_elf), SecretToken{}};

        elf.dt_needed_ = elf_binary->imported_libraries();

        if(auto soname =
            elf_binary->get(lief::DynamicEntry::TAG::SONAME); soname != nullptr)
        {
            if(auto temp_soname = soname->cast<lief::DynamicSharedObject>();
                temp_soname)
                elf.soname_ = temp_soname->name();
        }

        elf.exports_.reserve(elf_binary->dynamic_symbols().size() / 2);
        elf.imports_.reserve(elf_binary->dynamic_symbols().size() / 2);

        for(const auto& symbol : elf_binary->dynamic_symbols())
        {
            ElfFile::Symbol temp{.name = symbol.name(), .version_name = std::string{NO_VERSION}};

            if(auto version = symbol.symbol_version();
                version != nullptr && version->has_auxiliary_version()
            )
                temp.version_name = version->symbol_version_auxiliary()->name();

            if(symbol.is_exported())
                elf.exports_.emplace_back(std::move(temp));
            else if(symbol.is_imported())
                elf.imports_.emplace_back(std::move(temp));
        }

        return {std::move(elf)};
    }

    const fs::path& ElfFile::path() const noexcept
    {
        return path_to_elf_;
    }

    const ElfFile::dt_needed_t& ElfFile::needed() const noexcept
    {
        return dt_needed_;
    }

    const ElfFile::exports_t& ElfFile::exports() const noexcept
    {
        return exports_;
    }

    const ElfFile::imports_t& ElfFile::imports() const noexcept
    {
        return imports_;
    }

    const ElfFile::soname_t& ElfFile::soname() const noexcept
    {
        return soname_;
    }
}
