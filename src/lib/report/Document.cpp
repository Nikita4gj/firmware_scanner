#include <binoriq/utility/Overloaded.hpp>
#include <binoriq/report/Document.hpp>

#include <string_view>
#include <variant>
#include <string>

namespace binoriq::report {
    std::string_view status_text(Status status) noexcept
    {
        switch(status)
        {
            case Status::ok:      return "ok";
            case Status::partial: return "partial";
        }

        return "";
    }

    std::string_view layer_text(Layer layer) noexcept
    {
        switch(layer)
        {
            case Layer::l1: return "L1";
            case Layer::l2: return "L2";
            case Layer::l3: return "L3";
            case Layer::l4: return "L4";
        }

        return "";
    }

    std::string_view confidence_text(Confidence confidence) noexcept
    {
        switch(confidence)
        {
            case Confidence::high:   return "high";
            case Confidence::medium: return "medium";
            case Confidence::low:    return "low";
        }

        return "";
    }

    std::string_view kind_text(MatchKind kind) noexcept
    {
        switch(kind)
        {
            case MatchKind::opkg_record:    return "opkg_record";
            case MatchKind::apk_record:     return "apk_record";
            case MatchKind::version_string: return "version_string";
            case MatchKind::soname:         return "soname";
            case MatchKind::needed:         return "needed";
            case MatchKind::symbol_set:     return "symbol_set";
        }

        return "";
    }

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
