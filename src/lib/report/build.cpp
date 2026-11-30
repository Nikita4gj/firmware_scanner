#include <binoriq/layers/l2/VersionRecord.hpp>
#include <binoriq/utility/append_move.hpp>
#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/utility/Overloaded.hpp>
#include <binoriq/report/report_path.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/layers/l1/types.hpp>
#include <binoriq/scan/ScanResult.hpp>
#include <binoriq/report/Document.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/layers/Layer.hpp>
#include <binoriq/report/build.hpp>

#include <filesystem>
#include <functional>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <utility>
#include <variant>
#include <vector>
#include <tuple>
#include <map>

namespace {
    namespace utility = binoriq::utility;
    namespace report  = binoriq::report;
    namespace layers  = binoriq::layers;
    namespace fs      = std::filesystem;
    namespace scan    = binoriq::scan;

    [[nodiscard]] std::string output_path(const fs::path& path, const fs::path& root)
    {
        return report::escape(report::report_path(path, root));
    }

    //* file_errors по готовым значениям: экранированному пути и коду схемы,
    //* отсюда их берёт правило 2. Повторы снимаются после перевода: EIO и
    //* ENOENT на одном пути разные ec, но в выводе это одна запись read_failed
    [[nodiscard]] std::vector<report::FileError> file_errors_of(const std::vector<scan::ScanError>& scan_errors,
                                                               const fs::path& root)
    {
        std::vector<report::FileError> file_errors;

        file_errors.reserve(scan_errors.size());

        for(const auto& scan_error : scan_errors)
        {
            if(scan_error)
            {
                file_errors.emplace_back(report::FileError{
                    .path = output_path(scan_error.path, root),
                    .code = report::to_report_error(scan_error.ec)
                });
            }
        }

        //* Код как строка схемы, не как значение enum
        std::ranges::sort(file_errors, [](const auto& left, const auto& right) noexcept
        {
            if(left.path != right.path)
                return left.path < right.path;

            return report::code_text(left.code) < report::code_text(right.code);
        });

        const auto [first_repeat, last_repeat] = std::ranges::unique(file_errors);

        file_errors.erase(first_repeat, last_repeat);

        return file_errors;
    }

    [[nodiscard]] std::size_t unique_paths_count(const std::vector<report::FileError>& errors)
    {
        std::size_t unique_paths = 0;
        for(std::size_t i = 0; i < errors.size(); ++i)
            unique_paths += (i == 0 || errors[i].path != errors[i - 1].path);

        return unique_paths;
    }

    [[nodiscard]] decltype(report::Component::version) version_of(const layers::l1::Version& version)
    {
        if(version.has_value())
            return report::escape(version.value());

        return std::monostate{};
    }

    [[nodiscard]] report::Evidence l1_evidence(const layers::Observation& observation, const fs::path& root)
    {
        assert(observation.layer == layers::Layer::l1);
        //* observation.layer гарантирован диспетчеризацией variant
        const auto& package = std::get<layers::l1::PackageRecord>(observation.payload);

        const report::MatchKind kind = (package.manager == layers::l1::Manager::opkg)
            ? report::MatchKind::opkg_record
            : report::MatchKind::apk_record;

        return report::Evidence{
            .layer        = observation.layer,
            .kind         = kind,
            .path         = output_path(observation.path, root),
            .offset       = observation.offset,
            .match        = report::escape_truncated(package.record),
            .signature_id = std::nullopt
        };
    }

    [[nodiscard]] report::Evidence l2_evidence(const layers::Observation& observation, const fs::path& root)
    {
        assert(observation.layer == layers::Layer::l2);
        //* observation.layer гарантирован диспетчеризацией variant
        const auto& version_record = std::get<layers::l2::VersionRecord>(observation.payload);

        return report::Evidence{
            .layer        = observation.layer,
            .kind         = report::MatchKind::version_string,
            .path         = output_path(observation.path, root),
            .offset       = observation.offset,
            .match        = report::escape_truncated(version_record.match),
            .signature_id = version_record.signature_id
        };
    }

    [[nodiscard]] bool compare_evidence(const report::Evidence& first, const report::Evidence& second) noexcept
    {
        auto evidence_to_tuple = [](const report::Evidence& evidence)
        {
            return std::make_tuple(
                std::cref(evidence.layer),
                std::cref(evidence.path),
                std::cref(evidence.offset),
                report::kind_text(evidence.kind),
                std::cref(evidence.match.text),
                std::cref(evidence.signature_id),
                std::cref(evidence.match.truncated)
            );
        };

        return evidence_to_tuple(first) < evidence_to_tuple(second);
    }

    //* Компонент в карту по id. Нового id ещё нет — вставляется. Есть — к нему
    //* дописываются доказательства, уверенность становится наибольшей (правило 9.6):
    //* порядок слоёв в наблюдениях не задан, L1 может прийти и после L2
    void merge_component(std::map<std::string, report::Component>& components_map, report::Component component)
    {
        //* try_emplace при существующем ключе component не трогает, читать его дальше можно
        auto [it, inserted] = components_map.try_emplace(component.id(), std::move(component));

        if(!inserted)
        {
            it->second.confidence = std::max(it->second.confidence, component.confidence);
            utility::append_move(it->second.evidence, std::move(component.evidence));
        }
    }

    [[nodiscard]] std::vector<report::Component> components_of(const layers::Observations& observations,
                                                               const fs::path& root)
    {
        std::map<std::string, report::Component> components_map;

        for(const auto& observation : observations)
        {
            std::visit(utility::Overloaded{
                [&](const layers::l1::PackageRecord& package)
                {
                    merge_component(components_map, report::Component{
                        .name       = report::escape(package.name),
                        .version    = version_of(package.version),
                        .layer      = observation.layer,
                        .confidence = report::Confidence::high,
                        .evidence   = {
                            l1_evidence(observation, root)
                        }
                    });
                },
                [&](const layers::l2::VersionRecord& version_record)
                {
                    merge_component(components_map, report::Component{
                        .name       = report::escape(version_record.component_name),
                        .version    = report::escape(version_record.version),
                        .layer      = observation.layer,
                        .confidence = version_record.confidence,
                        .evidence   = {
                            l2_evidence(observation, root)
                        }
                    });
                }
            }, observation.payload);
        }

        std::vector<report::Component> components;

        components.reserve(components_map.size());

        for(auto& [id, component] : components_map)
        {
            std::ranges::sort(component.evidence, compare_evidence);

            const auto [first_unique, last_unique] = std::ranges::unique(component.evidence);
            component.evidence.erase(first_unique, last_unique);

            //* Порядок доказательств задаёт правило 2 — по слою, поэтому front —
            //* наименьший слой (L1, затем L2, затем L3), а не тот, где нашли первым
            assert(!component.evidence.empty());
            component.layer = component.evidence.front().layer;

            components.push_back(std::move(component));
        }

        return components;
    }
}

namespace binoriq::report {
    Document build_document(const scan::ScanResult& scanned, const fs::path& root)
    {
        auto errors = file_errors_of(scanned.errors, root);

        const Status status = errors.empty() ? Status::ok : Status::partial;

        const Stats file_stats{
            .files_seen        = scanned.files.size(),
            .elf_files         = scanned.elf.size(),
            .files_with_errors = unique_paths_count(errors)
        };

        return Document{
            .input           = escape(root.native()),
            .status          = status,
            .stats           = file_stats,
            .components      = components_of(scanned.observations, root),
            .file_errors     = std::move(errors)
        };
    }
}
