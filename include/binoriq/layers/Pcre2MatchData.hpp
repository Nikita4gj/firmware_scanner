#pragma once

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
}
