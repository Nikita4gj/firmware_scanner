#* 3.25 — минимум, с которого доступны нужные возможности пресетов
#* 3.31 — верхняя граница совместимости политик, проверенная на этом проекте
cmake_minimum_required(VERSION 3.25...3.31)

project(BINORIQ
        VERSION 0.1.0
        LANGUAGES CXX
        DESCRIPTION "Ядро «Binoriq»: опознание библиотек и версий в прошивках"
)

#* OFF — компилируемся по стандарту
set(CMAKE_CXX_EXTENSIONS OFF)
#* ON — генерируем compile_commands.json в PROJECT_BINARY_DIR
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
#* OFF: модулей C++20 в проекте нет. Иначе CMake 3.28+ сканирует каждый C++20-файл
#* и добавляет -fmodules-ts, а с этим флагом ccache файл не кеширует
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib/$<CONFIG>")

set(BINORIQ_CXX_STANDARD "cxx_std_20" CACHE STRING "Стандарт C++")

#* Чтобы include() искал модули в cmake/, а не только в стандартных путях
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

include(Warnings)
include(Coverage)
include(BuildTypes)
include(PrintFlags)
include(GNUInstallDirs)
include(FetchContent)

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)

#* Цель объявлена после add_subdirectory(tests), потому что зависит от целей оттуда
binoriq_add_coverage_report(unit_tests binoriq_cli)

#* В самом конце функция читает свойства целей
if(BINORIQ_PRINT_FLAGS)
    binoriq_print_flags(binoriq_core binoriq_cli unit_tests)
endif()
