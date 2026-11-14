#include <binoriq/utility/Overloaded.hpp>
#include <binoriq/report/Document.hpp>

#include <variant>
#include <string>

namespace binoriq::report {
    std::string Component::id() const
    {
        const std::string version_part = std::visit(
            binoriq::utility::Overloaded{
                [](const empty_version_t&)        -> std::string { return "?"; },
                [](const version_t& exact)        -> std::string { return exact; },
                [](const version_range_t& range)  -> std::string { return range.min + ".." + range.max; },
            },
            version);

        return name + "@" + version_part;
    }
}
