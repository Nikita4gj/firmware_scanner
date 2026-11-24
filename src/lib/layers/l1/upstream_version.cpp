#include <binoriq/layers/l1/upstream_version.hpp>

#include <string_view>
#include <optional>
#include <cstddef>
#include <string>

namespace binoriq::layers::l1 {
    Version extract_upstream_version(std::string_view version)
    {
        if(version.empty())
            return std::nullopt;

        std::size_t upstream_begin = 0;
        std::size_t upstream_end   = version.size();

        if(auto colon_pos = version.find(':'); colon_pos != std::string_view::npos)
            upstream_begin = colon_pos + 1;

        //* Дефис до эпохи к ревизии не относится: «a-b:c» даёт «c», а не вычитание с переполнением
        if(auto dash_pos = version.rfind('-'); dash_pos != std::string_view::npos && dash_pos >= upstream_begin)
            upstream_end = dash_pos;

        version = version.substr(upstream_begin, upstream_end - upstream_begin);

        return version.empty() ? std::nullopt : Version{std::string(version)};
    }
}
