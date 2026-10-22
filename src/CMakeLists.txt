add_library(otsos_core STATIC 
    version.cpp
    lib/walk/list_files.cpp
    lib/utility/Fd.cpp
    lib/elf/ElfFile.cpp
    lib/report/report_path.cpp
    )
add_library(otsos::core ALIAS otsos_core)

otsos_add_warnings(otsos_core)
otsos_enable_coverage(otsos_core)

target_include_directories(otsos_core PUBLIC ${PROJECT_SOURCE_DIR}/include)

target_compile_features(otsos_core PUBLIC ${OTSOS_CXX_STANDARD})

add_executable(otsos_cli cli/main.cpp)
target_link_libraries(otsos_cli PRIVATE otsos::core)