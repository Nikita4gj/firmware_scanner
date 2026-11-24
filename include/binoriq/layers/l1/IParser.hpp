#pragma once

#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>

#include <string_view>
#include <filesystem>
#include <concepts>

namespace binoriq::layers::l1 {
    class IParser
    {
        public:
            //* Создание и копирование

            IParser           ()               = default;

            IParser           (const IParser&) = delete;
            IParser& operator=(const IParser&) = delete;

            IParser           (IParser&&)      = delete;
            IParser& operator=(IParser&&)      = delete;

            virtual ~IParser  ()               = default;

            //* Доступ

            //* Путь к файлу базы относительно корня образа. Полный путь сканер склеивает
            //* сам на каждый прогон: парсер от образа не зависит
            [[nodiscard]] virtual std::string_view db_path() const noexcept = 0;

            //* Методы

            //* Разбирает содержимое файла базы и возвращает список найденных наблюдений.
            //* source — полный путь к файлу базы: он кладётся в каждое наблюдение
            [[nodiscard]] virtual Observations parse(std::string_view data, const std::filesystem::path& source) const = 0;
    };

    //* Концепт для статической проверки парсера пакетов
    template <typename T>
    concept PackageParser = std::derived_from<T, IParser> &&
    requires {
        { T::MANAGER } -> std::same_as<const Manager&>;
        { T::DB_PATH } -> std::same_as<const std::string_view&>;
    };
}
