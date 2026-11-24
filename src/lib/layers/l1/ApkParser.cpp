#include <binoriq/layers/l1/parse_packages.hpp>
#include <binoriq/layers/l1/ApkParser.hpp>

#include <string_view>
#include <filesystem>

namespace binoriq::layers::l1 {
    bool ApkParser::accepts(const FieldValues<KEY_COUNT>&) noexcept
    {
        return true;
    }

    std::string_view ApkParser::db_path() const noexcept
    {
        return DB_PATH;
    }

    Observations ApkParser::parse(std::string_view data, const std::filesystem::path& source) const
    {
        return parse_packages<ApkParser>(data, source);
    }
}
