FetchContent_Declare(lief
    GIT_REPOSITORY https://github.com/lief-project/LIEF.git
    GIT_TAG        1.0.0
    #* SYSTEM: заголовки LIEF подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)

set(LIEF_EXAMPLES OFF)
set(LIEF_C_API    OFF)
set(LIEF_PE       OFF)
set(LIEF_COFF     OFF)
set(LIEF_MACHO    OFF)
set(LIEF_DEX      OFF)
set(LIEF_ART      OFF)

if(NOT BINORIQ_PRINT_FLAGS)
    set(CMAKE_MESSAGE_LOG_LEVEL NOTICE)
endif()

FetchContent_MakeAvailable(lief)
unset(CMAKE_MESSAGE_LOG_LEVEL)

FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    #* SYSTEM: заголовки nlohmann/json подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)

#* JSON_BuildTests: тесты библиотеки здесь не запускаются
#* JSON_Install: ядро никто не устанавливает, нам нужен только target для линковки
set(JSON_BuildTests OFF)
set(JSON_Install    OFF)

FetchContent_MakeAvailable(json)

add_library(binoriq_core STATIC
    version.cpp
    lib/walk/list_files.cpp
    lib/utility/Fd.cpp
    lib/utility/file.cpp
    lib/utility/FileErrors.cpp
    lib/elf/ElfFile.cpp
    lib/elf/ElfErrors.cpp
    lib/elf/has_elf_magic.cpp
    lib/report/escape.cpp
    lib/report/ReportErrors.cpp
    lib/report/Document.cpp
    lib/report/dump.cpp
    lib/report/scan.cpp
    lib/report/build.cpp
    lib/report/report_path.cpp
    lib/cli/run.cpp
    lib/layers/l1/upstream_version.cpp
    lib/layers/l1/Block.cpp
    lib/layers/l1/parse_packages.cpp
    lib/layers/l1/OpkgParser.cpp
    lib/layers/l1/ApkParser.cpp
    lib/scan/FirmwareScanner.cpp
    )
add_library(binoriq::core ALIAS binoriq_core)

binoriq_add_warnings(binoriq_core)
binoriq_enable_coverage(binoriq_core)

target_link_libraries(binoriq_core PRIVATE LIEF::LIEF nlohmann_json::nlohmann_json)

target_include_directories(binoriq_core PUBLIC ${PROJECT_SOURCE_DIR}/include)

target_compile_features(binoriq_core PUBLIC ${BINORIQ_CXX_STANDARD})

add_executable(binoriq_cli cli/main.cpp)
target_link_libraries(binoriq_cli PRIVATE binoriq::core)
