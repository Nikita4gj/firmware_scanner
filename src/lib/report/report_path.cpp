#include <binoriq/report/report_path.hpp>

#include <filesystem>
#include <string>

namespace {
    namespace fs = std::filesystem;
}

namespace binoriq::report {
    std::string report_path(const fs::path& file, const fs::path& root)
    {
        return file.lexically_relative(root).generic_string();
    }
}
