#pragma once

#include <gtest/gtest.h>

#include <string_view>
#include <concepts>
#include <string>

namespace binoriq::test {
    namespace detail {
        template <typename T>
        concept StringOrStringView = std::same_as<T, const std::string&>
                                  || std::same_as<T, const std::string_view&>;
    }

    template <typename T>
    concept HasTestName = requires(const T& param)
    {
        { param.test_name } -> binoriq::test::detail::StringOrStringView;
    };

    template <HasTestName T>
    std::string case_name(const ::testing::TestParamInfo<T>& info)
    {
        return std::string(info.param.test_name);
    }
}
