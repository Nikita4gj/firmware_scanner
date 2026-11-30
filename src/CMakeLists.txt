FetchContent_Declare(lief
    GIT_REPOSITORY https://github.com/lief-project/LIEF.git
    GIT_TAG        1.0.0
    #* SYSTEM: заголовки LIEF подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)

#* В прошивках разбираем только ELF, LIEF_ELF остаётся включённым по умолчанию.
#* Каждый выключенный модуль — меньше файлов в сборке LIEF и меньше бинарник.
#* Все опции ниже объявлены в LIEF через option(), а LIEF требует CMake 3.24
#* (политика CMP0077 новая): обычной переменной хватает, кэш не нужен
#* LIEF_EXAMPLES: примеры LIEF на C++, отдельные программы
#* LIEF_C_API: обёртка LIEF для C, ядро работает через C++ API
#* LIEF_PE, LIEF_COFF: форматы Windows. Выключаются только вместе: LIEF
#* падает с FATAL_ERROR, если один из них включён без другого
#* LIEF_MACHO: форматы Apple
#* LIEF_DEX, LIEF_ART: байткод Android (Dalvik и ART)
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

FetchContent_Declare(PCRE2
    GIT_REPOSITORY https://github.com/PCRE2Project/pcre2.git
    GIT_TAG        pcre2-10.49
    #* SYSTEM: заголовки PCRE2 подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)

#* PCRE2_BUILD_TESTS: иначе тесты PCRE2 попадают в наш ctest
#* PCRE2_BUILD_PCRE2GREP: утилита pcre2grep ядру не нужна
#* PCRE2_SHOW_REPORT: без отчёта о конфигурации при каждой настройке
set(PCRE2_BUILD_TESTS     OFF)
set(PCRE2_BUILD_PCRE2GREP OFF)
set(PCRE2_SHOW_REPORT     OFF)

#* PCRE2_SUPPORT_JIT объявлен через set(CACHE), а не option(). У PCRE2
#* политика CMP0126 старая: при первой настройке set(CACHE) удаляет обычную
#* переменную с тем же именем, и JIT остался бы выключен. Поэтому кэш с FORCE
set(PCRE2_SUPPORT_JIT ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(PCRE2)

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
    lib/report/build.cpp
    lib/report/report_path.cpp
    lib/cli/run.cpp
    lib/layers/Pcre2Code.cpp
    lib/layers/Pcre2MatchData.cpp
    lib/layers/l2/load_l2_signatures.cpp
    lib/layers/l2/find_versions.cpp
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

target_link_libraries(binoriq_core PRIVATE LIEF::LIEF nlohmann_json::nlohmann_json pcre2-8)

target_include_directories(binoriq_core PUBLIC ${PROJECT_SOURCE_DIR}/include)

target_compile_features(binoriq_core PUBLIC ${BINORIQ_CXX_STANDARD})

target_compile_definitions(binoriq_core PRIVATE BINORIQ_SIGNATURES_DIR_DEFAULT="${PROJECT_SOURCE_DIR}/signatures")

#* PCRE2_CODE_UNIT_WIDTH: pcre2.h требует ширину символа до своего include.
#* Задана один раз на все .cpp ядра, чтобы она не разошлась между файлами.
#* PRIVATE: pcre2.h подключают только .cpp, в заголовки ядра он не попадает
target_compile_definitions(binoriq_core PRIVATE PCRE2_CODE_UNIT_WIDTH=8)

add_executable(binoriq_cli cli/main.cpp)
target_link_libraries(binoriq_cli PRIVATE binoriq::core)
