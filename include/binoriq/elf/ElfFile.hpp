#pragma once

#include <system_error>
#include <string_view>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace binoriq::elf {
    class ElfFile
    {
        private:
            //* Типы

            struct SecretToken { explicit SecretToken() = default; };

        public:
            //* Типы

            struct Symbol
            {
                std::string name;
                std::string version_name;

                bool operator==(const Symbol&) const = default;
            };

            using dt_needed_t = std::vector<std::string>;
            using exports_t   = std::vector<Symbol>;
            using imports_t   = std::vector<Symbol>;
            using soname_t    = std::string;

            //* Константы

            //* Начинаются с '\0': имя из таблицы строк ELF обрывается на первом '\0',
            //* поэтому настоящие SONAME и имя версии с этими значениями совпасть не могут
            static constexpr std::string_view NO_SONAME {"\0no soname",  10};
            static constexpr std::string_view NO_VERSION{"\0no version", 11};

            //* Создание и копирование

            explicit ElfFile  (std::filesystem::path path_to_elf, SecretToken token) noexcept;

            ElfFile           (const ElfFile&)     = delete;
            ElfFile& operator=(const ElfFile&)     = delete;

            ElfFile           (ElfFile&&) noexcept = default;
            ElfFile& operator=(ElfFile&&) noexcept = default;

            ~ElfFile          ()                   = default;

            //* Читает и разбирает файл. Ссылку в последнем компоненте пути не открывает (O_NOFOLLOW).
            //* Объект: файл разобран. nullopt и чистый ec: это не ELF (не обычный файл, короче магии,
            //* не та магия). nullopt и ошибка в ec: errno от open, fstat или чтения; is_a_directory
            //* для каталога; too_many_symbolic_link_levels для ссылки; ElfErrors::file_too_large
            //* больше 512 МиБ; ElfErrors::file_parse_failed, если магия на месте, но заголовок,
            //* сегменты или DYNAMIC не сходятся
            [[nodiscard]] static std::optional<ElfFile> create(std::filesystem::path path_to_elf, std::error_code& ec);

            //* Доступ

            [[nodiscard]] const std::filesystem::path&  path()    const noexcept;
            [[nodiscard]] const dt_needed_t&            needed()  const noexcept;
            [[nodiscard]] const exports_t&              exports() const noexcept;
            [[nodiscard]] const imports_t&              imports() const noexcept;
            [[nodiscard]] const soname_t&               soname()  const noexcept;

        private:
            //* Поля

            std::filesystem::path path_to_elf_;
            dt_needed_t           dt_needed_;
            exports_t             exports_;
            imports_t             imports_;
            soname_t              soname_;
    };
}
