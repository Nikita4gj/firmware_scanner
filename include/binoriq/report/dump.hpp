#pragma once

#include <binoriq/report/Document.hpp>

#include <string>

//* Каноническая запись вывода: правило 1 в docs/output-schema/rules.md
namespace binoriq::report {
    //* Одна строка, ключи по алфавиту, не-ASCII как есть, "\n" в конце.
    //* Массивы выходят в том порядке, как их собрали: порядок по правилу 2
    //* наводит сборка, nlohmann сортирует только ключи объектов
    [[nodiscard]] std::string dump(const Document& document);
}
