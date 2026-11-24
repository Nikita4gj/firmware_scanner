#pragma once

#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/IParser.hpp>

#include <string_view>
#include <filesystem>

namespace binoriq::layers::l1 {
    //* Разбирает базу пакетов по спецификации конкретного парсера ParserT (KEYS, DB_PATH, accepts).
    //* Определение и явное инстанцирование — в parse_packages.cpp.
    //* source — полный путь к файлу базы, он кладётся в каждое наблюдение.
    template <PackageParser ParserT>
    [[nodiscard]] Observations parse_packages(std::string_view data, const std::filesystem::path& source);
}
