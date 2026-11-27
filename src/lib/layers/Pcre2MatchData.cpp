#include <binoriq/layers/Pcre2MatchData.hpp>
#include <binoriq/layers/Pcre2Code.hpp>

#include <pcre2.h>

#include <cassert>
#include <new>

namespace binoriq::layers {
    Pcre2MatchData create_pcre2_match_data(const Pcre2Code& code)
    {
        assert(code != nullptr);

        Pcre2MatchData match_data{pcre2_match_data_create_from_pattern(code.get(), nullptr)};

        if(!match_data)
            throw std::bad_alloc{};

        return match_data;
    }
}

namespace binoriq::layers::detail {
    void Pcre2MatchDataDeleter::operator()(pcre2_real_match_data_8* match_data) const noexcept
    {
        pcre2_match_data_free(match_data);
    }
}
