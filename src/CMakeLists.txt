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

if(NOT OTSOS_PRINT_FLAGS)
    set(CMAKE_MESSAGE_LOG_LEVEL NOTICE)
endif()

FetchContent_MakeAvailable(lief)
unset(CMAKE_MESSAGE_LOG_LEVEL)

add_library(otsos_core STATIC
    version.cpp
    lib/walk/list_files.cpp
    lib/utility/Fd.cpp
    lib/utility/file.cpp
    lib/utility/FileErrors.cpp
    lib/elf/ElfFile.cpp
    lib/elf/ElfErrors.cpp
    lib/report/report_path.cpp
    )
add_library(otsos::core ALIAS otsos_core)

otsos_add_warnings(otsos_core)
otsos_enable_coverage(otsos_core)

target_link_libraries(otsos_core PRIVATE LIEF::LIEF)

target_include_directories(otsos_core PUBLIC ${PROJECT_SOURCE_DIR}/include)

target_compile_features(otsos_core PUBLIC ${OTSOS_CXX_STANDARD})

add_executable(otsos_cli cli/main.cpp)
target_link_libraries(otsos_cli PRIVATE otsos::core)