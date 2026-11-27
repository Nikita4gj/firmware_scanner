#pragma once

#include <binoriq/layers/l2/Signature.hpp>

#include <filesystem>
#include <optional>
#include <string>

namespace binoriq::layers::l2 {
    //* Каталог сигнатур: BINORIQ_SIGNATURES_DIR, если переменная задана и непустая,
    //* иначе signatures/ в исходниках (BINORIQ_SIGNATURES_DIR_DEFAULT из CMake)
    [[nodiscard]] std::filesystem::path signatures_dir();

    //* Загружает dir/l2.json в формате 2, сигнатуры по возрастанию id.
    //* nullopt и текст с путём в error: файл не открывается, не читается, не обычный
    //* или больше предела; битый JSON; корень или правило не по формату; шаблон
    //* не компилируется или в нём не одна группа; id повторяется
    [[nodiscard]] std::optional<Signatures> load_l2_signatures(const std::filesystem::path& signature_dir,
                                                               std::string& error);
}
