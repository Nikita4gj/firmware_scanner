#include <binoriq/layers/l1/upstream_version.hpp>
#include <binoriq/layers/l1/parse_packages.hpp>
#include <binoriq/layers/l1/OpkgParser.hpp>
#include <binoriq/layers/l1/ApkParser.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Block.hpp>

#include <string_view>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <string>

namespace binoriq::layers::l1 {
    template <PackageParser ParserT>
    Observations parse_packages(std::string_view data, const std::filesystem::path& source)
    {
        static_assert(ParserT::KEYS.size() > 0);

        std::size_t cursor = 0;

        Observations observations;

        while(const auto block = next_block(data, cursor))
        {
            //* Запись, где какой-то из ключей повторяется, битая: пропускается целиком
            const auto fields = block->extract_fields(ParserT::KEYS);

            if(!fields.has_value())
                continue;

            const FieldValue& package = fields->at(ParserT::PACKAGE_FIELD);
            const FieldValue& version = fields->at(ParserT::VERSION_FIELD);

            if(!package.has_value() || !ParserT::accepts(fields.value()))
                continue;

            observations.emplace_back(Observation{
                .layer   = Layer::l1,
                .path    = source,
                .offset  = block->offset,
                .payload = PackageRecord{
                    .manager = ParserT::MANAGER,
                    .name    = std::string(package.value()),
                    .version = version.has_value() ? extract_upstream_version(version.value()) : std::nullopt,
                    .record  = std::string(block->payload)
                }
            });
        }

        return observations;
    }

    template Observations parse_packages<OpkgParser>(std::string_view, const std::filesystem::path&);
    template Observations parse_packages<ApkParser>(std::string_view, const std::filesystem::path&);
}
