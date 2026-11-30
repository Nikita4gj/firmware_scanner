#pragma once

#include <binoriq/layers/l2/Signature.hpp>
#include <binoriq/layers/l1/IParser.hpp>
#include <binoriq/scan/ScanResult.hpp>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <memory>
#include <vector>

namespace binoriq::scan {
    class FirmwareScanner
    {
        private:
            //* Типы

            //* Результат проверки файлов на магию ELF
            struct ElfPass
            {
                std::vector<std::filesystem::path> elf;
                std::vector<ScanError>             errors;
            };

            //* Наблюдения одного слоя и ошибки, встреченные при их сборе
            struct LayerPass
            {
                std::vector<layers::Observation> observations;
                std::vector<ScanError>           errors;
            };

            //* Константы

            //* Предел размера базы пакетов: 64 МиБ защищает от зависания на битых
            //* образах и спама в память. Настоящие базы много меньше
            static constexpr std::size_t MAX_DB_SIZE = std::size_t{64} << 20;

            //* Предел размера ELF для L2 (правило 9.3): 512 МиБ. Обязан совпадать с
            //* MAX_FILE_SIZE в ElfFile.cpp: на одном файле поиск L2 и разбор ELF
            //* должны давать одну и ту же ошибку
            static constexpr std::size_t MAX_ELF_SIZE = std::size_t{512} << 20;

            //* Методы

            //* ELF по магии 7F 45 4C 46. Нечитаемый файл не ELF, а ошибка на его путь
            [[nodiscard]] ElfPass scan_elf(const std::vector<std::filesystem::path>& files) const;

            //* Базы пакетов L1: путь базы root / db_path() каждого парсера ищется среди файлов
            //* обхода, поэтому ссылки по дороге к ней не проходятся (правило 4.8). Ошибки
            //* открытия, чтения и превышения размера идут на путь базы
            [[nodiscard]] LayerPass scan_l1(const std::vector<std::filesystem::path>& files,
                                            const std::filesystem::path& root) const;

            //* Строки версий L2 (правило 9): каждый ELF читается целиком и по нему ищется
            //* каждая сигнатура. Больше MAX_ELF_SIZE — ошибка file_too_large, ELF-файлом
            //* он остаётся. Ошибки открытия и чтения идут на путь файла
            [[nodiscard]] LayerPass scan_l2(const std::vector<std::filesystem::path>& elf_files) const;

        public:
            //* Создание и копирование

            //* Инициализирует парсеры баз пакетов L1 (Opkg, Apk), сигнатур L2 нет
            FirmwareScanner           ();

            //* То же и сигнатуры L2
            explicit FirmwareScanner  (layers::l2::Signatures l2_signatures);

            FirmwareScanner           (const FirmwareScanner&)     = delete;
            FirmwareScanner& operator=(const FirmwareScanner&)     = delete;

            FirmwareScanner           (FirmwareScanner&&) noexcept = default;
            FirmwareScanner& operator=(FirmwareScanner&&) noexcept = default;

            ~FirmwareScanner          ()                           = default;

            //* Методы

            //* nullopt и ошибка в ec: корня нет, это не каталог или он не читается.
            //* Ошибки внутри дерева идут в errors, файл без магии ELF ошибкой не считается
            [[nodiscard]] std::optional<ScanResult> scan(const std::filesystem::path& root, std::error_code& ec) const;

        private:
            //* Поля

            std::vector<std::unique_ptr<layers::l1::IParser>> l1_parsers_;
            layers::l2::Signatures                            l2_signatures_;
    };
}
