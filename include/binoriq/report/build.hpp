#pragma once

#include <binoriq/report/Document.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <string_view>

//* Сборка Document из результата обхода: то, что в M2 делает ядро целиком
namespace binoriq::report {
    //* Обход root и сборка документа без компонентов: детекции к этой вехе ещё нет.
    //* input_as_given — путь, как его передали ядру: он попадает в input.path
    //* экранированным (правило 3). Пути file_errors экранируются здесь же, и
    //* сортировка идёт уже по готовым значениям (правило 2), не по сырым
    //* nullopt с ошибкой в ec: кривой вход, это код 2, JSON не выводится
    [[nodiscard]] std::optional<Document> build_document(const std::filesystem::path& root,
                                                          std::string_view input_as_given,
                                                          std::error_code& ec);
}
