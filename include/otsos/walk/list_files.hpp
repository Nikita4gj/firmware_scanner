#pragma once

#include <otsos/walk/Walk.hpp>

#include <filesystem>

namespace otsos::walk {
    [[nodiscard]] WalkResult list_files(const std::filesystem::path& path_to_root);
}
