#pragma once

#include <system_error>
#include <type_traits>

namespace binoriq::utility {
    enum class FileErrors : int
    {
        file_too_short   = 1, //* Файл кончился раньше, чем прочитано nbytes
        buffer_too_small = 2, //* pos + nbytes не помещается в буфер
        file_too_large   = 3  //* Файл больше предела, который задал вызывающий
    };

    [[nodiscard]] const std::error_category& file_category()                 noexcept;
    [[nodiscard]] std::error_code            make_error_code(FileErrors err) noexcept;
}

namespace std {
    template<>
    struct is_error_code_enum<binoriq::utility::FileErrors> : true_type {};
}

