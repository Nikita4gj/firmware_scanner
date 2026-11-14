#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/utility/Overloaded.hpp>
#include <binoriq/report/Document.hpp>
#include <binoriq/report/dump.hpp>
#include <binoriq/version.hpp>

#include <nlohmann/json.hpp>

#include <string_view>
#include <utility>
#include <variant>
#include <string>

namespace {
    namespace report = binoriq::report;

    using nlohmann::json;

    //* Названия как в схеме: layer с номером в верхнем регистре, kind буквально
    std::string_view layer_text(report::Layer layer) noexcept
    {
        switch(layer)
        {
            case report::Layer::l1: return "L1";
            case report::Layer::l2: return "L2";
            case report::Layer::l3: return "L3";
            case report::Layer::l4: return "L4";
        }

        return "";
    }

    std::string_view status_text(report::Status status) noexcept
    {
        switch(status)
        {
            case report::Status::ok:      return "ok";
            case report::Status::partial: return "partial";
        }

        return "";
    }

    std::string_view confidence_text(report::Confidence confidence) noexcept
    {
        switch(confidence)
        {
            case report::Confidence::high:   return "high";
            case report::Confidence::medium: return "medium";
            case report::Confidence::low:    return "low";
        }

        return "";
    }

    std::string_view kind_text(report::MatchKind kind) noexcept
    {
        switch(kind)
        {
            case report::MatchKind::opkg_record:    return "opkg_record";
            case report::MatchKind::version_string: return "version_string";
            case report::MatchKind::soname:         return "soname";
            case report::MatchKind::needed:         return "needed";
            case report::MatchKind::symbol_set:     return "symbol_set";
        }

        return "";
    }

    json json_of(const report::VersionRange& range)
    {
        return { {"max", range.max}, {"min", range.min} };
    }

    json json_of(const report::Evidence& evidence)
    {
        json item = json::object();

        item["layer"] = std::string(layer_text(evidence.layer));
        item["kind"]  = std::string(kind_text(evidence.kind));
        item["path"]  = evidence.path;

        //* В выводе у symbol_set offset есть всегда, в том числе null
        if(evidence.offset)
            item["offset"] = *evidence.offset;
        else
            item["offset"] = nullptr;

        item["match"] = evidence.match.text;

        //* «Не обрезан» записывается отсутствием поля, false схема не принимает
        if(evidence.match.truncated)
            item["match_truncated"] = true;

        if(evidence.signature_id)
            item["signature_id"] = *evidence.signature_id;

        return item;
    }

    json json_of(const report::Component& component)
    {
        json item = json::object();

        item["id"]   = component.id();
        item["name"] = component.name;

        item["version"]       = nullptr;
        item["version_range"] = nullptr;

        //* Оба поля есть всегда: заполнено не больше одного, у name@? оба null
        std::visit(
            binoriq::utility::Overloaded{
                [](const report::Component::empty_version_t&) noexcept {},
                [&item](const report::Component::version_t& version)
                { item["version"] = version; },
                [&item](const report::Component::version_range_t& version_range)
                { item["version_range"] = json_of(version_range); }
            },
            component.version
        );

        item["layer"]      = std::string(layer_text(component.layer));
        item["confidence"] = std::string(confidence_text(component.confidence));

        json evidence = json::array();

        for(const auto& proof : component.evidence)
            evidence.emplace_back(json_of(proof));

        item["evidence"] = std::move(evidence);

        return item;
    }

    json json_of(const report::FileError& error)
    {
        return { {"code", std::string(report::code_text(error.code))},
                 {"message", report::make_error_code(error.code).message()},
                 {"path", error.path} };
    }
}

namespace binoriq::report {
    std::string dump(const Document& document)
    {
        json doc = json::object();

        doc["schema_version"] = Document::SCHEMA_VERSION;
        doc["scanner"] = { {"name", Document::SCANNER_NAME},
                            {"version", binoriq::version()} };
        doc["input"] = { {"path", document.input} };

        doc["status"] = std::string(status_text(document.status));

        doc["stats"] = {
            {"files_seen",        document.stats.files_seen},
            {"elf_files",         document.stats.elf_files},
            {"files_with_errors", document.stats.files_with_errors}
        };

        json components = json::array();

        for(const auto& component : document.components)
            components.emplace_back(json_of(component));

        doc["components"] = std::move(components);

        json file_errors = json::array();

        for(const auto& error : document.file_errors)
            file_errors.emplace_back(json_of(error));

        doc["file_errors"] = std::move(file_errors);

        return doc.dump(-1, ' ', false) + "\n";
    }
}
