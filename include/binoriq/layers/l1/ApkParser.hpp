#pragma once

#include <binoriq/layers/l1/parse_packages.hpp>
#include <binoriq/layers/l1/IParser.hpp>
#include <binoriq/layers/l1/types.hpp>

#include <string_view>
#include <filesystem>
#include <cstddef>
#include <array>

namespace binoriq::layers::l1 {
    class ApkParser final : public IParser
    {
        private:
            template <PackageParser ParserT>
            friend Observations parse_packages(std::string_view data, const std::filesystem::path& source);

            //* Константы

            static constexpr auto KEYS = std::to_array<std::string_view>({
                "P:",
                "V:"
            });

            //* Индексы полей в KEYS и в результате extract_fields
            static constexpr std::size_t PACKAGE_FIELD = 0;
            static constexpr std::size_t VERSION_FIELD = 1;

            static_assert(KEYS[PACKAGE_FIELD] == "P:" && KEYS[VERSION_FIELD] == "V:",
                          "индексы полей разошлись с порядком KEYS");

            //* Число ключей: по нему parse_packages инстанцируется для этого формата
            static constexpr std::size_t KEY_COUNT = KEYS.size();

            //* Методы

            //* В базе apk лежат только установленные пакеты, поля статуса у записи нет
            [[nodiscard]] static bool accepts(const FieldValues<KEY_COUNT>&) noexcept;

        public:
            //* Константы

            //* Менеджер, который parse_packages кладёт в каждую запись
            static constexpr Manager MANAGER = Manager::apk;

            //* Относительный путь к файлу базы в образе
            static constexpr std::string_view DB_PATH = "lib/apk/db/installed";

            //* Создание и копирование

            ApkParser           ()                 = default;

            ApkParser           (const ApkParser&) = delete;
            ApkParser& operator=(const ApkParser&) = delete;

            ApkParser           (ApkParser&&)      = delete;
            ApkParser& operator=(ApkParser&&)      = delete;

            ~ApkParser          () override        = default;

            //* Доступ

            [[nodiscard]] std::string_view db_path() const noexcept override;

            //* Методы

            [[nodiscard]] Observations parse(std::string_view data, const std::filesystem::path& source) const override;
    };
}
