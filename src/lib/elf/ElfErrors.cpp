#include <otsos/elf/ElfErrors.hpp>

#include <string>

namespace {
    using otsos::elf::ElfErrors;

    class ElfCategory final : public std::error_category
    {
        public:
            const char* name() const noexcept override
            {
                return "otsos.elf";
            }

            std::string message(int err_val) const override
            {
                switch(static_cast<ElfErrors>(err_val))
                {
                    case ElfErrors::file_parse_failed:
                        return "cannot parse file";
                    case ElfErrors::file_too_large:
                        return "file is too large";
                }
                return "unknown error";
            }
    };
}

namespace otsos::elf {
    const std::error_category& elf_category() noexcept
    {
        static const ElfCategory instance;
        return instance;
    }

    std::error_code make_error_code(ElfErrors err) noexcept
    {
        return { static_cast<int>(err), elf_category() };
    }
}
