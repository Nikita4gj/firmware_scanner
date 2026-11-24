#pragma once

#include <filesystem>
#include <string>

//* Пути и корень в виде, который требует схема вывода (docs/output-schema)
namespace binoriq::report {
    //* Путь file относительно root через '/'. file начинается с root, как пути из list_files
    [[nodiscard]] std::string report_path(const std::filesystem::path& file,
                                          const std::filesystem::path& root);
}
