#pragma once

#include <otsos/walk/Walk.hpp>

#include <system_error>
#include <filesystem>
#include <string>
#include <vector>

//* Пути и корень в том виде, как их требует схема вывода (docs/output-schema).
//* list_files отдаёт пути с корнем в начале и в порядке fs::path, это
//* удобно внутри ядра. Здесь они переводятся в вид для JSON.
namespace otsos::walk {
    //* Корень, который передали ядру, должен существовать, быть каталогом
    //* и читаться. Пустой ec — можно обходить. Иначе это кривой вход: код возврата 2,
    //* а не запись в file_errors.
    [[nodiscard]] std::error_code check_root(const std::filesystem::path& root);

    //* Путь для вывода: относительно корня, через '/', без ведущего '/'.
    //* file — путь из list_files, то есть он начинается с root.
    [[nodiscard]] std::string report_path(const std::filesystem::path& file,
                                          const std::filesystem::path& root);

    //* То же для всего списка, в каноническом порядке: по байтам строки,
    //* как в эталоне на Python. fs::path сравнивает по частям пути,
    //* поэтому у него "a/b" < "a-b", а по байтам наоборот ('-' 0x2d < '/' 0x2f).
    [[nodiscard]] std::vector<std::string> report_paths(const Files& files,
                                                        const std::filesystem::path& root);
}
