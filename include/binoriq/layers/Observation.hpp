#pragma once

#include <binoriq/layers/l2/VersionRecord.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/layers/Layer.hpp>

#include <filesystem>
#include <optional>
#include <cstdint>
#include <variant>
#include <vector>

namespace binoriq::layers {
    //* Наблюдение слоя в файле прошивки.
    //* layer: слой распознавания, зафиксировавший наблюдение.
    //* path: полный сырой путь к файлу в образе; относительный путь считает build.
    //* offset: байтовое смещение начала блока/находки в файле (nullopt у symbol_set L3).
    //* payload: полезная нагрузка конкретного слоя (PackageRecord для L1, VersionRecord для L2).
    struct Observation
    {
        using payload_t = std::variant<l1::PackageRecord, l2::VersionRecord>;

        Layer                        layer;
        std::filesystem::path        path;
        std::optional<std::uint64_t> offset;
        payload_t                    payload;
    };

    using Observations = std::vector<Observation>;
}
