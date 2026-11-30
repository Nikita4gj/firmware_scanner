#include <binoriq/layers/l2/VersionRecord.hpp>
#include <binoriq/layers/l2/find_versions.hpp>
#include <binoriq/layers/Pcre2MatchData.hpp>
#include <binoriq/layers/Observation.hpp>

#include <pcre2.h>

#include <unordered_set>
#include <string_view>
#include <filesystem>
#include <cstddef>
#include <cstdint>
#include <string>
#include <span>

namespace {
    namespace fs = std::filesystem;

    constexpr std::string_view VERSION_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                               "abcdefghijklmnopqrstuvwxyz"
                                               "0123456789"
                                               "+._~-";

    bool is_valid_version(std::string_view version)
    {
        return !version.empty() && version.find_first_not_of(VERSION_CHARS) == std::string_view::npos;
    }
}

namespace binoriq::layers::l2 {
    Observations find_versions(std::span<const std::uint8_t> data, const Signature& signature, const fs::path& source)
    {
        if(data.empty())
            return {};

        Observations observations;

        const auto match_data = create_pcre2_match_data(signature.pattern);

        std::size_t start_offset = 0;

        std::unordered_set<std::string_view> seen_versions;

        while(true)
        {
            const int code = pcre2_match(signature.pattern.get(), data.data(), data.size(), start_offset, 0, match_data.get(), nullptr);

            //* Шаблон по правилу 9.2 пустой строки не даёт, +1 — чтобы цикл
            //* не встал на месте, если такой шаблон всё же придёт
            if(code < 0)
                break;

            const auto* ovector = pcre2_get_ovector_pointer(match_data.get());
            start_offset = ovector[1] + std::size_t(ovector[0] == ovector[1]);

            if(code == 1)
                continue;

            std::size_t version_length = ovector[3] - ovector[2];
            std::size_t match_length   = ovector[1] - ovector[0];

            std::string_view version(reinterpret_cast<const char*>(data.data() + ovector[2]), version_length);
            std::string_view match(reinterpret_cast<const char*>(data.data() + ovector[0]), match_length);

            if(!is_valid_version(version) || seen_versions.contains(version) || match.empty())
                continue;

            seen_versions.emplace(version);

            observations.emplace_back(Observation{
                .layer   = Layer::l2,
                .path    = source,
                .offset  = ovector[0],
                .payload = VersionRecord{
                    .signature_id   = signature.id,
                    .component_name = signature.component_name,
                    .version        = std::string(version),
                    .match          = std::string(match),
                    .confidence     = signature.confidence
                }
            });
        }

        return observations;
    }
}
