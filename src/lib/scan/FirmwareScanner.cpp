#include <binoriq/layers/l2/find_versions.hpp>
#include <binoriq/scan/FirmwareScanner.hpp>
#include <binoriq/layers/l1/OpkgParser.hpp>
#include <binoriq/layers/l1/ApkParser.hpp>
#include <binoriq/utility/append_move.hpp>
#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/elf/has_elf_magic.hpp>
#include <binoriq/walk/list_files.hpp>
#include <binoriq/utility/file.hpp>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <algorithm>
#include <optional>
#include <cassert>
#include <utility>
#include <memory>
#include <vector>
#include <tuple>

namespace {
    namespace fs = std::filesystem;
}

namespace binoriq::scan {
    FirmwareScanner::FirmwareScanner()
    {
        //* Без reserve: количество парсеров фиксировано и определяется кодом
        l1_parsers_.emplace_back(std::make_unique<layers::l1::OpkgParser>());
        l1_parsers_.emplace_back(std::make_unique<layers::l1::ApkParser>());
    }

    FirmwareScanner::FirmwareScanner(layers::l2::Signatures l2_signatures) : FirmwareScanner()
    {
        l2_signatures_ = std::move(l2_signatures);
    }

    FirmwareScanner::ElfPass FirmwareScanner::scan_elf(const std::vector<fs::path>& files) const
    {
        ElfPass result;

        for(const auto& file_path : files)
        {
            std::error_code elf_ec;

            if(elf::has_elf_magic(file_path, elf_ec))
                result.elf.emplace_back(file_path);
            else if(elf_ec)   //* Нечитаемый файл не ELF, а ошибка на его путь
                result.errors.emplace_back(ScanError{ .path = file_path, .ec = elf_ec });
        }

        return result;
    }

    FirmwareScanner::LayerPass FirmwareScanner::scan_l1(const std::vector<fs::path>& files,
                                                        const fs::path& root) const
    {
        if(l1_parsers_.empty())
            return {};

        LayerPass result;

        for(const auto& parser : l1_parsers_)
        {
            assert(parser != nullptr);
            const auto full_db_path = root / parser->db_path();

            auto it = std::ranges::find(files, full_db_path);

            if(it == files.end())
                continue;

            std::error_code l1_ec;

            const auto file = utility::open_regular_file(full_db_path, l1_ec);

            if(l1_ec)
                result.errors.emplace_back(ScanError{ .path = full_db_path, .ec = l1_ec });
            if(!file.has_value() || file->size == 0)
                continue;

            //* Предел проверяется до выделения памяти
            if(file->size > MAX_DB_SIZE)
            {
                result.errors.emplace_back(ScanError{ .path = full_db_path, .ec = utility::FileErrors::file_too_large });
                continue;
            }

            utility::FileBuffer file_data(file->size);

            std::ignore = utility::read_from_file(file->fd, file_data, 0, file->size, l1_ec);

            if(l1_ec)
            {
                result.errors.emplace_back(ScanError{ .path = full_db_path, .ec = l1_ec });
                continue;
            }

            const std::string_view content{reinterpret_cast<const char*>(file_data.data()), file_data.size()};

            utility::append_move(result.observations, parser->parse(content, full_db_path));
        }

        return result;
    }

    FirmwareScanner::LayerPass FirmwareScanner::scan_l2(const std::vector<fs::path>& elf_files) const
    {
        if(l2_signatures_.empty())
            return {};

        LayerPass result;

        for(const auto& elf : elf_files)
        {
            std::error_code l2_ec;
            const auto file_buffer = utility::read_regular_file(elf, MAX_ELF_SIZE, l2_ec);

            if(!file_buffer.has_value())
            {
                if(l2_ec)
                    result.errors.emplace_back(ScanError{ .path = elf, .ec = l2_ec });
                continue;
            }

            for(const auto& signature : l2_signatures_)
            {
                utility::append_move(result.observations,
                    layers::l2::find_versions(*file_buffer, signature, elf));
            }
        }

        return result;
    }

    std::optional<ScanResult> FirmwareScanner::scan(const fs::path& root, std::error_code& ec) const
    {
        ec.clear();

        auto walked = walk::list_files(root);

        //* Сбой корня: результата нет, nullopt с ошибкой в ec. Эталонный scan.py
        //* в этом случае бросает OSError
        for(const auto& failure : walked.errors)
        {
            if(failure && failure.path == root)
            {
                ec = failure.ec;
                return std::nullopt;
            }
        }

        ScanResult result;

        utility::append_move(result.files, std::move(walked.files));
        utility::append_move(result.errors, std::move(walked.errors));

        auto elf_pass = scan_elf(result.files);

        utility::append_move(result.elf, std::move(elf_pass.elf));
        utility::append_move(result.errors, std::move(elf_pass.errors));

        auto l1_pass = scan_l1(result.files, root);

        utility::append_move(result.observations, std::move(l1_pass.observations));
        utility::append_move(result.errors, std::move(l1_pass.errors));

        auto l2_pass = scan_l2(result.elf);

        utility::append_move(result.observations, std::move(l2_pass.observations));
        utility::append_move(result.errors, std::move(l2_pass.errors));

        return result;
    }
}
