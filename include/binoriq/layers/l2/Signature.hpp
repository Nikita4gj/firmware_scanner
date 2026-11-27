#pragma once

#include <binoriq/layers/Confidence.hpp>
#include <binoriq/layers/Pcre2Code.hpp>

#include <string>
#include <vector>

namespace binoriq::layers::l2 {
    //* Сигнатура L2 из signatures/l2.json (формат 2).
    //* id: уникален среди L2 и L3, попадает в signature_id отчёта.
    //* component_name: имя компонента в отчёте.
    //* anchor: байты якоря, \xNN в файле уже переведены в байт. Входит в каждое
    //* совпадение pattern; по якорям автомат отбирает сигнатуры для файла.
    //* pattern: скомпилированный шаблон, ровно одна группа — версия
    struct Signature
    {
        std::string id;
        std::string component_name;
        Confidence  confidence;
        std::string anchor;
        Pcre2Code   pattern;
    };

    //* Загруженные сигнатуры L2 по возрастанию id
    using Signatures = std::vector<Signature>;
}
