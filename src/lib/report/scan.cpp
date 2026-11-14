#include <binoriq/report/report_path.hpp>
#include <binoriq/elf/has_elf_magic.hpp>
#include <binoriq/walk/list_files.hpp>
#include <binoriq/report/scan.hpp>
#include <binoriq/walk/Walk.hpp>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <utility>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    using binoriq::report::ScanError;

    //* Сколько разных путей в списке, снятом уже по (path, ec): одинаковые пути
    //* стоят после сортировки подряд
    std::size_t unique_paths(const std::vector<ScanError>& errors)
    {
        std::size_t count = 0;

        for(std::size_t i = 0; i < errors.size(); ++i)
            if(i == 0 || errors[i].path != errors[i - 1].path)
                ++count;

        return count;
    }

    //* Ошибки без точных повторов по (path, ec), одинаковые пути подряд. ec
    //* сравниваются по адресу категории и значению: такой порядок стабилен в
    //* одном запуске и годится для снятия повторов, но не для вывода
    void dedup_sort(std::vector<ScanError>& errors)
    {
        const auto by_path_then_ec = [](const ScanError& left, const ScanError& right) noexcept
        {
            if(left.path != right.path)
                return left.path < right.path;

            return left.ec < right.ec;
        };

        std::ranges::sort(errors, by_path_then_ec);

        const auto [first_inside, last_inside] = std::ranges::unique(errors);

        errors.erase(first_inside, last_inside);
    }
}

namespace binoriq::report {
    std::optional<ScanResult> scan(const fs::path& root, std::error_code& ec)
    {
        ec.clear();

        const binoriq::walk::WalkResult walked = binoriq::walk::list_files(root);

        //* Сбой корня: результата нет, nullopt с ошибкой в ec. Эталонный scan.py
        //* в этом случае бросает OSError
        for(const binoriq::walk::WalkError& failure : walked.errors)
        {
            if(failure.path == root)
            {
                ec = failure.ec;
                return std::nullopt;
            }
        }

        //* list_files хранит путь ошибки полным, в ScanError он идёт относительным
        std::vector<ScanError> errors;

        errors.reserve(walked.errors.size());

        for(const binoriq::walk::WalkError& failure : walked.errors)
            errors.emplace_back(ScanError{ .path = report_path(failure.path, root), .ec = failure.ec });

        //* Пути и ELF собираются в одном проходе по walked.files: относительный
        //* путь берётся у того файла, который читается здесь. Нельзя брать его из
        //* готового отсортированного списка: порядок fs::path не совпадает с
        //* байтовым, перестановка отправит путь чужого файла ELF-у и ошибке
        std::vector<std::string> files;
        std::vector<std::string> elf;

        files.reserve(walked.files.size());

        for(const fs::path& file : walked.files)
        {
            std::string     relative = report_path(file, root);
            std::error_code magic_ec;

            if(binoriq::elf::has_elf_magic(file, magic_ec))
                elf.emplace_back(relative);
            else if(magic_ec)   //* Нечитаемый файл не ELF, а ошибка на его путь
                errors.emplace_back(ScanError{ .path = relative, .ec = magic_ec });

            files.emplace_back(std::move(relative));
        }

        std::ranges::sort(files);
        std::ranges::sort(elf);

        dedup_sort(errors);

        const std::size_t elf_count   = elf.size();
        const std::size_t with_errors = unique_paths(errors);

        return ScanResult{
            .files  = std::move(files),
            .elf    = std::move(elf),
            .errors = std::move(errors),
            .stats  = { .files_seen        = walked.files.size(),
                        .elf_files         = elf_count,
                        .files_with_errors = with_errors },
        };
    }
}
