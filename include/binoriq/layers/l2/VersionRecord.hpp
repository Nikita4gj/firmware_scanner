#pragma once

#include <binoriq/layers/Confidence.hpp>

#include <string>

namespace binoriq::layers::l2 {
    //* Данные находки L2 (правило 9.6). Слой, путь и смещение лежат в Observation.
    //* signature_id: id сработавшей сигнатуры, попадает в signature_id доказательства.
    //* component_name: имя компонента из сигнатуры.
    //* version: группа 1, проверена по правилу 9.5.
    //* match: всё совпадение, сырые байты; экранирует build.
    //* confidence: уверенность из сигнатуры
    struct VersionRecord
    {
        std::string signature_id;
        std::string component_name;
        std::string version;
        std::string match;
        Confidence  confidence;
    };
}
