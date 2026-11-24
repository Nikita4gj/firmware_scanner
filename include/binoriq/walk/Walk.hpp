#pragma once

#include <system_error>
#include <filesystem>
#include <vector>

namespace binoriq::walk {
    struct WalkError
    {
        std::filesystem::path path;
        std::error_code       ec;

        bool operator==(const WalkError&) const noexcept = default;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return static_cast<bool>(ec);
        }
    };

    using Errors = std::vector<WalkError>;
    using Files  = std::vector<std::filesystem::path>;

    struct WalkResult
    {
        Files  files;
        Errors errors;
    };
}
