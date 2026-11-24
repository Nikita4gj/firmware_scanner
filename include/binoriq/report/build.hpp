#pragma once

#include <binoriq/scan/ScanResult.hpp>
#include <binoriq/report/Document.hpp>

#include <filesystem>

//* Сборка Document из результата сканирования
namespace binoriq::report {
    //* Собирает Document по схеме вывода:
    //* - root: путь к корню образа (экранируется в input.path и служит базой для относительных путей);
    //* - stats: files_seen и elf_files из списков scanned, files_with_errors по готовому file_errors (правило 7);
    //* - file_errors: ScanError переводится в код схемы и экранированный относительный путь, без дублей (правило 2);
    //* - components: наблюдения переводятся в компоненты с Evidence;
    //* - status: ok, если file_errors пуст, иначе partial.
    [[nodiscard]] Document build_document(const scan::ScanResult& scanned,
                                          const std::filesystem::path& root);
}
