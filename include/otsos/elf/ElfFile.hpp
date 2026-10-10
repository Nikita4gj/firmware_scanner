#pragma once

#include <system_error>
#include <filesystem>
#include <optional>

namespace otsos::elf {
    class ElfFile
    {   
        private:
            struct SecretToken { explicit SecretToken() = default; };

        public:        
            explicit ElfFile  (std::filesystem::path path_to_elf, SecretToken token) noexcept;

            ElfFile           (const ElfFile&)     = delete;
            ElfFile& operator=(const ElfFile&)     = delete;

            ElfFile           (ElfFile&&) noexcept = default;
            ElfFile& operator=(ElfFile&&) noexcept = default;

            ~ElfFile          ()                   = default;

            [[nodiscard]] static std::optional<ElfFile> create(std::filesystem::path path_to_elf, std::error_code& ec);
            
            [[nodiscard]] const std::filesystem::path& path() const noexcept;

        private:
            std::filesystem::path path_to_elf_;
    };
}
