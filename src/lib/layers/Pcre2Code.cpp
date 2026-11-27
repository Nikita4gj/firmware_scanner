#include <binoriq/layers/Pcre2Code.hpp>

#include <pcre2.h>

#include <string_view>
#include <cstddef>
#include <format>
#include <string>
#include <array>
#include <tuple>

namespace {
    //* Буфер под текст ошибки PCRE2, сообщения у неё короткие
    constexpr std::size_t PCRE2_MESSAGE_SIZE = 256;
}

namespace binoriq::layers {
    Pcre2Code create_pcre2_code(std::string_view pattern, std::string& error)
    {
        error.clear();

        int        error_code   = 0;
        PCRE2_SIZE error_offset = 0;

        Pcre2Code code{pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.data()), pattern.size(), 0,
                                     &error_code, &error_offset, nullptr)};

        if(!code)
        {
            std::array<PCRE2_UCHAR, PCRE2_MESSAGE_SIZE> message{};

            std::ignore = pcre2_get_error_message(error_code, message.data(), message.size());
            error       = std::format("{} at offset {}", reinterpret_cast<const char*>(message.data()), error_offset);

            return code;
        }

        //* При ошибке JIT в объекте остаётся байткод, и pcre2_match работает интерпретатором
        std::ignore = pcre2_jit_compile(code.get(), PCRE2_JIT_COMPLETE);

        return code;
    }
}

namespace binoriq::layers::detail {
    void Pcre2CodeDeleter::operator()(pcre2_real_code_8* code) const noexcept
    {
        pcre2_code_free(code);
    }
}
