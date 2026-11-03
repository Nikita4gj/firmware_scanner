#pragma once

#include <binoriq/walk/Walk.hpp>

#include <system_error>
#include <filesystem>
#include <string>
#include <vector>

//* Пути и корень в виде, который требует схема вывода (docs/output-schema)
namespace binoriq::report {
    //* true: корень существует, это каталог и он читается.
    //* false: причина в ec, это кривой вход (код возврата 2)
    [[nodiscard]] bool check_root(const std::filesystem::path& root, std::error_code& ec);

    //* Путь file относительно root через '/'. file начинается с root, как пути из list_files
    [[nodiscard]] std::string report_path(const std::filesystem::path& file,
                                          const std::filesystem::path& root);

    //* report_path для каждого файла, отсортированные по байтам, как в эталоне на Python.
    //* У fs::path порядок другой: "lib/x" < "lib-old"
    [[nodiscard]] std::vector<std::string> report_paths(const walk::Files& files,
                                                        const std::filesystem::path& root);
}
