#include <binoriq/report/errors.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/report/scan.hpp>
#include <binoriq/version.hpp>

#include <system_error>
#include <filesystem>
#include <algorithm>
#include <optional>
#include <utility>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    using binoriq::report::Document;
    using binoriq::report::FileError;

    using binoriq::report::code_text;

    //* file_errors без повторов, по готовым значениям: экранированному пути и
    //* коду, отсюда их берёт правило 2
    std::vector<FileError> file_errors_of(const std::vector<binoriq::report::ScanError>& scan_errors)
    {
        std::vector<FileError> errors;

        for(const auto& scan_error : scan_errors)
            errors.push_back({ .path = binoriq::report::escape(scan_error.path),
                               .code = scan_error.code });

        //* Готовый порядок (правило 2): экранированный путь побайтово, code как
        //* строка схемы, не как значение enum
        std::ranges::sort(errors, [](const FileError& left, const FileError& right) noexcept
        {
            if(left.path != right.path)
                return left.path < right.path;

            return code_text(left.code) < code_text(right.code);
        });

        return errors;
    }
}

namespace binoriq::report {
    std::optional<Document> build_document(const fs::path& root, std::string_view input_as_given, std::error_code& ec)
    {
        const std::optional<ScanResult> result = scan(root, ec);

        if(!result)
            return std::nullopt;

        const std::vector<FileError> errors = file_errors_of(result->errors);

        return Document{ .scanner_name    = "binoriq",
                         .scanner_version = std::string(binoriq::version()),
                         .input           = escape(input_as_given),
                         .status          = errors.empty() ? Status::ok : Status::partial,
                         .stats           = result->stats,
                         .components      = {},
                         .file_errors     = std::move(errors) };
    }
}
