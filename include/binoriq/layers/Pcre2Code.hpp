#pragma once

#include <memory>

struct pcre2_real_code_8;

namespace binoriq::layers {
    namespace detail {
        struct Pcre2CodeDeleter
        {
            void operator()(pcre2_real_code_8*) const noexcept;
        };
    }

    using Pcre2Code = std::unique_ptr<pcre2_real_code_8, detail::Pcre2CodeDeleter>;
}
