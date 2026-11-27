#include <binoriq/layers/Pcre2Code.hpp>

#include <pcre2.h>

namespace binoriq::layers::detail {
    void Pcre2CodeDeleter::operator()(pcre2_real_code_8* code) const noexcept
    {
        pcre2_code_free(code);
    }
}
