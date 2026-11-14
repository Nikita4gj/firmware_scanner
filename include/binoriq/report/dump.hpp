#pragma once

#include <binoriq/report/Document.hpp>

#include <string>

//* Каноническая запись вывода: правило 1 в docs/output-schema/rules.md
namespace binoriq::report {
    //* Одна строка, ключи по алфавиту, не-ASCII как есть, "\n" в конце.
    //* Массивы выходят в том порядке, в каком лежат в Document: dump их не
    //* сортирует, nlohmann упорядочивает только ключи объектов
    [[nodiscard]] std::string dump(const Document& document);
}
