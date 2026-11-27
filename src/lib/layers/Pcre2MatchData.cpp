#include <binoriq/layers/Pcre2MatchData.hpp>

#include <pcre2.h>

namespace binoriq::layers::detail {
    void Pcre2MatchDataDeleter::operator()(pcre2_real_match_data_8* match_data) const noexcept
    {
        pcre2_match_data_free(match_data);
    }
}
