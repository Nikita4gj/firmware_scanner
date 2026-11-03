#pragma once

#include <binoriq/walk/Walk.hpp>

#include <filesystem>

namespace binoriq::walk {
    [[nodiscard]] WalkResult list_files(const std::filesystem::path& path_to_root);
}
