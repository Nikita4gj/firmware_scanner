#include <binoriq/report/errors.hpp>
#include <binoriq/report/dump.hpp>

#include <nlohmann/json.hpp>

#include <string_view>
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
        item["kind"] = std::string(kind_text(evidence.kind));
        item["path"] = evidence.path;

        //* Выводе у symbol_set offset есть всегда, в том числе null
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

        item["id"] = component.id;
        item["name"] = component.name;

        //* version и version_range заданы ровно одно из двух, второе null
        if(component.version)
        {
            item["version"] = *component.version;
            item["version_range"] = nullptr;
        }
        else
        {
            item["version"] = nullptr;
            item["version_range"] = json_of(*component.version_range);
        }

        item["layer"] = std::string(layer_text(component.layer));
        item["confidence"] = std::string(confidence_text(component.confidence));

        item["evidence"] = json::array();

        for(const auto& proof : component.evidence)
            item["evidence"].push_back(json_of(proof));

        return item;
    }

    json json_of(const report::FileError& error)
    {
        return { {"code", std::string(report::code_text(error.code))},
                 {"message", std::string(report::message(error.code))},
                 {"path", error.path} };
    }
}

namespace binoriq::report {
    std::string dump(const Document& document)
    {
        json doc = json::object();

        doc["schema_version"] = std::string(SCHEMA_VERSION);
        doc["scanner"] = { {"name", document.scanner_name},
                            {"version", document.scanner_version} };
        doc["input"] = { {"path", document.input} };

        doc["status"] = std::string(status_text(document.status));

        doc["stats"] = {
            {"files_seen",        document.stats.files_seen},
            {"elf_files",         document.stats.elf_files},
            {"files_with_errors", document.stats.files_with_errors}
        };

        json components = json::array();

        for(const auto& component : document.components)
            components.push_back(json_of(component));

        doc["components"] = components;

        json file_errors = json::array();

        for(const auto& error : document.file_errors)
            file_errors.push_back(json_of(error));

        doc["file_errors"] = file_errors;

        return doc.dump(-1, ' ', false) + "\n";
    }
}
