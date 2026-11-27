#pragma once

#include <string_view>
#include <memory>
#include <string>

struct pcre2_real_code_8;

namespace binoriq::layers {
    namespace detail {
        struct Pcre2CodeDeleter
        {
            void operator()(pcre2_real_code_8*) const noexcept;
        };
    }

    using Pcre2Code = std::unique_ptr<pcre2_real_code_8, detail::Pcre2CodeDeleter>;

    //* Компилирует шаблон по байтам (без PCRE2_UTF), затем строит машинный код (JIT).
    //* Если JIT не собрался, шаблон всё равно рабочий: pcre2_match выполнит байткод.
    //* Пустой Pcre2Code и текст в error: шаблон не компилируется (текст PCRE2 и позиция)
    [[nodiscard]] Pcre2Code create_pcre2_code(std::string_view pattern, std::string& error);
}
