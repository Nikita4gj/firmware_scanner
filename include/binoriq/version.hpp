#pragma once

#include <string_view>

namespace binoriq {
    [[nodiscard]] std::string_view version() noexcept;
}
