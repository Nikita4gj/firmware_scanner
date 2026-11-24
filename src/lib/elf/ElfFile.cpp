#include <binoriq/elf/has_elf_magic.hpp>
#include <binoriq/elf/ElfErrors.hpp>
#include <binoriq/utility/file.hpp>
#include <binoriq/elf/ElfFile.hpp>

#include <LIEF/BinaryStream/VectorStream.hpp>
#include <LIEF/ELF/DynamicSharedObject.hpp>
#include <LIEF/ELF/SymbolVersionAux.hpp>
#include <LIEF/ELF/SymbolVersion.hpp>
#include <LIEF/ELF/ParserConfig.hpp>
#include <LIEF/ELF/Parser.hpp>
#include <LIEF/ELF/Binary.hpp>
#include <LIEF/ELF/Symbol.hpp>
#include <LIEF/logging.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <string>
#include <memory>
#include <tuple>

namespace {
    namespace fs   = std::filesystem;
    namespace lief = LIEF::ELF;

    constexpr std::size_t MAX_FILE_SIZE = std::size_t{512} << 20; //* 512 МиБ

    //* ELF целиком в file_buffer. Магия проверяется до размера: большой файл без
    //* магии не ELF, а не file_too_large. Чтение идёт с начала, магия в том
    //* числе: четыре лишних байта проще отдельной склейки
    bool read_elf_file(const fs::path& path_to_elf, binoriq::utility::FileBuffer& file_buffer, std::error_code& ec)
    {
        ec.clear();
        file_buffer.clear();

        const std::optional<binoriq::utility::RegularFile> file = binoriq::utility::open_regular_file(path_to_elf, ec);

        if(!file.has_value())
            return false;

        if(!binoriq::elf::has_elf_magic(file.value(), ec))
            return false;

        if(file->size > MAX_FILE_SIZE)
        {
            ec = binoriq::elf::ElfErrors::file_too_large;
            return false;
        }

        file_buffer.resize(file->size);

        std::ignore = binoriq::utility::read_from_file(file->fd, file_buffer, 0, file->size, ec);

        return !ec;
    }

    [[nodiscard]] bool check_valid_elf_header(const lief::Binary& elf_binary) noexcept
    {
        return elf_binary.type() != lief::Header::CLASS::NONE;
    }

    [[nodiscard]] bool check_program_header_count(const lief::Binary& elf_binary) noexcept
    {
        return elf_binary.segments().size() == elf_binary.header().numberof_segments();
    }

    [[nodiscard]] bool check_dynamic_entries(const lief::Binary& elf_binary) noexcept
    {
        return !(elf_binary.has(lief::Segment::TYPE::DYNAMIC) && elf_binary.dynamic_entries().empty());
    }
}

namespace binoriq::elf {
    ElfFile::ElfFile(fs::path path_to_elf, [[maybe_unused]] SecretToken token)
            : path_to_elf_(std::move(path_to_elf)), soname_{NO_SONAME} {}

    std::optional<ElfFile> ElfFile::create(fs::path path_to_elf, std::error_code& ec)
    {
        ec.clear();

        utility::FileBuffer file_buffer;

        if(!read_elf_file(path_to_elf, file_buffer, ec))
            return std::nullopt;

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

        auto stream = std::make_unique<LIEF::VectorStream>(std::move(file_buffer));

        std::unique_ptr<const lief::Binary> elf_binary = lief::Parser::parse(std::move(stream), parser_conf);

        //* В LIEF 1.0.0 nullptr бывает только при пустом потоке или неверной магии, и то и другое
        //* отсечено выше. Проверка остаётся на случай, если новая версия LIEF начнёт отказывать сама
        if(elf_binary == nullptr)
        {
            ec = ElfErrors::file_parse_failed;
            return std::nullopt;
        }

        if(!check_valid_elf_header    (*elf_binary) ||
           !check_program_header_count(*elf_binary) ||
           !check_dynamic_entries     (*elf_binary)
        )
        {
            ec = ElfErrors::file_parse_failed;
            return std::nullopt;
        }

        ElfFile elf{std::move(path_to_elf), SecretToken{}};

        elf.dt_needed_ = elf_binary->imported_libraries();

        if(auto soname =
            elf_binary->get(lief::DynamicEntry::TAG::SONAME); soname != nullptr)
        {
            if(auto dynamic_so = soname->cast<lief::DynamicSharedObject>();
                dynamic_so != nullptr)
                elf.soname_ = dynamic_so->name();
        }

        elf.exports_.reserve(elf_binary->dynamic_symbols().size() / 2);
        elf.imports_.reserve(elf_binary->dynamic_symbols().size() / 2);

        for(const auto& symbol : elf_binary->dynamic_symbols())
        {
            ElfFile::Symbol entry{.name = symbol.name(), .version_name = std::string{NO_VERSION}};

            if(auto version = symbol.symbol_version();
                version != nullptr && version->has_auxiliary_version()
            )
                entry.version_name = version->symbol_version_auxiliary()->name();

            if(symbol.is_exported())
                elf.exports_.emplace_back(std::move(entry));
            else if(symbol.is_imported())
                elf.imports_.emplace_back(std::move(entry));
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
