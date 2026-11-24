#pragma once

#include <binoriq/layers/Observation.hpp>
#include <binoriq/walk/Walk.hpp>

#include <filesystem>
#include <vector>

namespace binoriq::scan {
    //* Ошибка на путь файла или каталога — тот же тип, что у обхода. path сырой и полный,
    //* как его дал обход; относительный путь и экранирование делает build.
    //* ec исходный: от ОС, FileErrors или ElfErrors
    using ScanError = walk::WalkError;

    //* Результат прогона по образу. Все пути сырые и полные, порядок не задан:
    //* build сортирует по готовым значениям (правило 2)
    struct ScanResult
    {
        std::vector<std::filesystem::path> files;           //* обычные файлы из обхода
        std::vector<std::filesystem::path> elf;             //* файлы с магией 7F 45 4C 46
        std::vector<ScanError>             errors;          //* ошибки обхода и проходов вместе
        layers::Observations               observations;    //* наблюдения всех слоёв
    };
}
