#pragma once

#include <binoriq/report/Document.hpp>
#include <binoriq/report/scan.hpp>

#include <string_view>

//* Сборка Document из результата обхода
namespace binoriq::report {
    //* components пустой: компоненты на вход не передаются. input_as_given:
    //* путь, как его передали ядру, он попадает в input.path экранированным
    //* (правило 3). ec ошибок переводится в код схемы (правило 4.6), пути
    //* экранируются, file_errors идут по готовым значениям без повторов
    //* (правило 2): разные ec с одним кодом на одном пути дают одну запись
    [[nodiscard]] Document build_document(const ScanResult& scanned, std::string_view input_as_given);
}
