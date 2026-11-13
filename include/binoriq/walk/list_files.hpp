#pragma once

#include <binoriq/walk/Walk.hpp>

#include <filesystem>

namespace binoriq::walk {
    //* Обычные файлы под path_to_root и ошибки обхода. Ссылки внутри дерева
    //* пропускаются, корень-ссылка разыменовывается. Каталоги в files не попадают.
    //* Пути полные, начинаются с path_to_root. Порядок files и errors — порядок
    //* обхода, он не задан
    [[nodiscard]] WalkResult list_files(const std::filesystem::path& path_to_root);
}
