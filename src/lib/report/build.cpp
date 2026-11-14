#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/scan.hpp>

#include <string_view>
#include <algorithm>
#include <utility>
#include <vector>

namespace {
    using binoriq::report::FileError;
    using binoriq::report::ScanError;

    using binoriq::report::code_text;

    //* file_errors по готовым значениям: экранированному пути и коду схемы,
    //* отсюда их берёт правило 2. Повторы снимаются после перевода: EIO и
    //* ENOENT на одном пути разные ec, но в выводе это одна запись read_failed
    std::vector<FileError> file_errors_of(const std::vector<ScanError>& scan_errors)
    {
        std::vector<FileError> errors;

        errors.reserve(scan_errors.size());

        for(const ScanError& scan_error : scan_errors)
            errors.emplace_back(FileError{ .path = binoriq::report::escape(scan_error.path),
                                           .code = binoriq::report::to_report_error(scan_error.ec) });

        //* Код как строка схемы, не как значение enum
        std::ranges::sort(errors, [](const FileError& left, const FileError& right) noexcept
        {
            if(left.path != right.path)
                return left.path < right.path;

            return code_text(left.code) < code_text(right.code);
        });

        const auto [first_repeat, last_repeat] = std::ranges::unique(errors);

        errors.erase(first_repeat, last_repeat);

        return errors;
    }
}

namespace binoriq::report {
    Document build_document(const ScanResult& scanned, std::string_view input_as_given)
    {
        std::vector<FileError> errors = file_errors_of(scanned.errors);

        const Status status = errors.empty() ? Status::ok : Status::partial;

        return Document{
                        .input           = escape(input_as_given),
                        .status          = status,
                        .stats           = scanned.stats,
                        .components      = {},
                        .file_errors     = std::move(errors) };
    }
}
