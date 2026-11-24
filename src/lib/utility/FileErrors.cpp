#include <binoriq/utility/FileErrors.hpp>

#include <string>

namespace {
    using binoriq::utility::FileErrors;

    class FileCategory final : public std::error_category
    {
        public:
            const char* name() const noexcept override
            {
                return "binoriq.file";
            }

            std::string message(int err_val) const override
            {
                switch(static_cast<FileErrors>(err_val))
                {
                    case FileErrors::file_too_short:
                        return "file too short";
                    case FileErrors::buffer_too_small:
                        return "buffer too small";
                    case FileErrors::file_too_large:
                        return "file too large";
                }
                return "unknown error";
            }
    };
}

namespace binoriq::utility {
    const std::error_category& file_category() noexcept
    {
        static const FileCategory instance;
        return instance;
    }

    std::error_code make_error_code(FileErrors err) noexcept
    {
        return { static_cast<int>(err), file_category() };
    }
}
