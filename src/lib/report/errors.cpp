#include <binoriq/report/errors.hpp>

namespace binoriq::report {
    std::string_view code_text(ErrorCode code) noexcept
    {
        switch(code)
        {
        case ErrorCode::read_failed:        return "read_failed";
        case ErrorCode::permission_denied:  return "permission_denied";
        case ErrorCode::parse_failed:       return "parse_failed";
        case ErrorCode::unsupported_format: return "unsupported_format";
        case ErrorCode::too_large:          return "too_large";
        case ErrorCode::timeout:            return "timeout";
        }

        return "";
    }

    std::string_view message(ErrorCode code) noexcept
    {
        switch(code)
        {
        case ErrorCode::read_failed:        return "cannot read file";
        case ErrorCode::permission_denied:  return "permission denied";
        case ErrorCode::parse_failed:       return "cannot parse file";
        case ErrorCode::unsupported_format: return "unsupported file format";
        case ErrorCode::too_large:          return "file is too large";
        case ErrorCode::timeout:            return "processing timed out";
        }

        return "";
    }

    ErrorCode error_code(const std::error_code& ec) noexcept
    {
        //* У errc::permission_denied то же значение, что у универсального Permission
        if(ec.value() == static_cast<int>(std::errc::permission_denied))
            return ErrorCode::permission_denied;

        return ErrorCode::read_failed;
    }
}
