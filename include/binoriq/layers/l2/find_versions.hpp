#pragma once

#include <binoriq/layers/l2/Signature.hpp>
#include <binoriq/layers/Observation.hpp>

#include <filesystem>
#include <cstdint>
#include <span>

namespace binoriq::layers::l2 {
    //* Наблюдения одной сигнатуры в байтах файла (правила 9.4 и 9.5): непересекающиеся
    //* совпадения слева направо; совпадение с версией не по 9.5 пропускается; из
    //* одинаковых версий остаётся первое. source — полный путь к файлу, он кладётся
    //* в каждое наблюдение. Какие сигнатуры перебирать, решает вызывающий
    [[nodiscard]] Observations find_versions(std::span<const std::uint8_t> data, const Signature& signature,
                                             const std::filesystem::path& source);
}
