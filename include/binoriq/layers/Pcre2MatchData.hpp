#pragma once

#include <binoriq/layers/Pcre2Code.hpp>

#include <memory>

struct pcre2_real_match_data_8;

namespace binoriq::layers {
    namespace detail {
        struct Pcre2MatchDataDeleter
        {
            void operator()(pcre2_real_match_data_8*) const noexcept;
        };
    }

    using Pcre2MatchData = std::unique_ptr<pcre2_real_match_data_8, detail::Pcre2MatchDataDeleter>;

    //* Буфер совпадений под шаблон code, размер по числу его групп. code непустой.
    //* Бросает std::bad_alloc, если PCRE2 не выделила память
    [[nodiscard]] Pcre2MatchData create_pcre2_match_data(const Pcre2Code& code);
}
