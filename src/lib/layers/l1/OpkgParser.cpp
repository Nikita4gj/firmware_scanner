#include <binoriq/layers/l1/parse_packages.hpp>
#include <binoriq/layers/l1/OpkgParser.hpp>

#include <string_view>
#include <sstream>
#include <string>

namespace {
    //* Status в opkg — три слова: want, flag и state. Файлы пакета стоят в образе,
    //* когда state — installed, даже при want = deinstall. Слова после третьего
    //* не смотрятся, как у sscanf в libopkg/pkg_parse.c
    bool status_check(std::string_view status)
    {
        std::istringstream in{std::string(status)};
        std::string want;
        std::string flag;
        std::string state;

        if(!(in >> want >> flag >> state))
            return false;

        return state == "installed";
    }
}

namespace binoriq::layers::l1 {
    bool OpkgParser::accepts(const FieldValues<KEY_COUNT>& fields)
    {
        return fields[STATUS_FIELD].has_value() && status_check(fields[STATUS_FIELD].value());
    }

    std::string_view OpkgParser::db_path() const noexcept
    {
        return DB_PATH;
    }

    Observations OpkgParser::parse(std::string_view data, const std::filesystem::path& source) const
    {
        return parse_packages<OpkgParser>(data, source);
    }
}
