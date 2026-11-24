#pragma once

#include <binoriq/layers/l1/parse_packages.hpp>
#include <binoriq/layers/l1/IParser.hpp>
#include <binoriq/layers/l1/types.hpp>

#include <string_view>
#include <filesystem>
#include <cstddef>
#include <array>

namespace binoriq::layers::l1 {
    class OpkgParser final : public IParser
    {
        private:
            template <PackageParser ParserT>
            friend Observations parse_packages(std::string_view data, const std::filesystem::path& source);

            //* Константы

            static constexpr auto KEYS = std::to_array<std::string_view>({
                "Package:",
                "Version:",
                "Status:"
            });

            //* Индексы полей в KEYS и в результате extract_fields
            static constexpr std::size_t PACKAGE_FIELD = 0;
            static constexpr std::size_t VERSION_FIELD = 1;
            static constexpr std::size_t STATUS_FIELD  = 2;

            static_assert(KEYS[PACKAGE_FIELD] == "Package:" && KEYS[VERSION_FIELD] == "Version:"
                          && KEYS[STATUS_FIELD] == "Status:", "индексы полей разошлись с порядком KEYS");

            //* Число ключей: по нему parse_packages инстанцируется для этого формата
            static constexpr std::size_t KEY_COUNT = KEYS.size();

            //* Методы

            //* Проверяет статус пакета opkg. Запись принимается, если поле Status
            //* присутствует и третьим словом содержит «installed».
            [[nodiscard]] static bool accepts(const FieldValues<KEY_COUNT>& fields);

        public:
            //* Константы

            //* Менеджер, который parse_packages кладёт в каждую запись
            static constexpr Manager MANAGER = Manager::opkg;

            //* Относительный путь к файлу базы в образе
            static constexpr std::string_view DB_PATH = "usr/lib/opkg/status";

            //* Создание и копирование

            OpkgParser           ()                  = default;

            OpkgParser           (const OpkgParser&) = delete;
            OpkgParser& operator=(const OpkgParser&) = delete;

            OpkgParser           (OpkgParser&&)      = delete;
            OpkgParser& operator=(OpkgParser&&)      = delete;

            ~OpkgParser          () override         = default;

            //* Доступ

            [[nodiscard]] std::string_view db_path() const noexcept override;

            //* Методы

            [[nodiscard]] Observations parse(std::string_view data, const std::filesystem::path& source) const override;
    };
}
