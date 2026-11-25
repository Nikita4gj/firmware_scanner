FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
    #* SYSTEM: заголовки gtest подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)
FetchContent_MakeAvailable(googletest)

set(BINORIQ_TEST_SO_PATH ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libfixture.so)
set(BINORIQ_TEST_SO_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/elf_tests/fixtures)

add_custom_command(
    OUTPUT  ${BINORIQ_TEST_SO_PATH}
    DEPENDS ${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.cpp ${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.map
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
    COMMAND ${CMAKE_CXX_COMPILER} -fPIC -shared -Wl,--as-needed -Wl,-soname,libfixture.so.1
    -Wl,--version-script=${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.map
    -o ${BINORIQ_TEST_SO_PATH} ${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.cpp
)

add_custom_target(
    build_fixture_so
    ALL
    DEPENDS ${BINORIQ_TEST_SO_PATH}
)

#* Тот же исходник без libc, без SONAME и без скрипта версий: в файле нет
#* NEEDED и нет .gnu.version, на нём проверяется случай «у символа нет версии»
set(BINORIQ_TEST_SO_NOSTD_PATH ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libfixture_nostd.so)

add_custom_command(
    OUTPUT  ${BINORIQ_TEST_SO_NOSTD_PATH}
    DEPENDS ${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.cpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
    COMMAND ${CMAKE_CXX_COMPILER} -fPIC -shared -nostdlib
    -o ${BINORIQ_TEST_SO_NOSTD_PATH} ${BINORIQ_TEST_SO_SOURCE_DIR}/libfixture.cpp
)

add_custom_target(
    build_fixture_nostd_so
    ALL
    DEPENDS ${BINORIQ_TEST_SO_NOSTD_PATH}
)

add_executable(unit_tests
    version_test.cpp
    layers_tests/Block_tests.cpp
    layers_tests/OpkgParser_tests.cpp
    layers_tests/ApkParser_tests.cpp
    layers_tests/upstream_version_tests.cpp
    scan_tests/FirmwareScanner_tests.cpp
    walk_tests/list_files_tests.cpp
    utility_tests/Fd_tests.cpp
    utility_tests/file_tests.cpp
    utility_tests/FileErrors_tests.cpp
    utility_tests/append_move_tests.cpp
    helpers/test_dir.cpp
    helpers/printers.cpp
    elf_tests/ElfFile_tests.cpp
    elf_tests/ElfErrors_tests.cpp
    elf_tests/has_elf_magic_tests.cpp
    report_tests/report_path_tests.cpp
    report_tests/escape_tests.cpp
    report_tests/ReportErrors_tests.cpp
    report_tests/dump_tests.cpp
    report_tests/build_tests.cpp
    report_tests/Document_tests.cpp
    cli_tests/run_tests.cpp
)

target_link_libraries(unit_tests PRIVATE GTest::gtest_main GTest::gmock binoriq::core nlohmann_json::nlohmann_json)

target_include_directories(unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)

target_compile_definitions(unit_tests PRIVATE
    BINORIQ_LIBFIXTURE="${BINORIQ_TEST_SO_PATH}"
    BINORIQ_LIBFIXTURE_NOSTD="${BINORIQ_TEST_SO_NOSTD_PATH}"
    #* Векторы правила 3 — общий эталон C++ и Python, tests/report_tests/escape_tests.cpp
    BINORIQ_ESCAPE_VECTORS="${PROJECT_SOURCE_DIR}/docs/output-schema/checks/escape_vectors.json"
)

add_dependencies(unit_tests build_fixture_so build_fixture_nostd_so)

#* Данные покрытия накапливаются между прогонами: .gcda складывают счётчики,
#* а .profraw просто остаются от прошлых pid. Поэтому перед тестами их надо
#* удалять, и делает это тест-фикстура.
if(BINORIQ_COVERAGE_SUPPORTED)
    add_test(NAME coverage-clean COMMAND ${BINORIQ_COVERAGE_CLEAN_COMMAND})

    set_tests_properties(coverage-clean PROPERTIES
        FIXTURES_SETUP coverage-data
    )

    set(BINORIQ_TEST_PROPERTIES PROPERTIES FIXTURES_REQUIRED coverage-data)

    #* Окружение задаётся здесь, а не в тестовом пресете: тогда путь к сырым
    #* данным живёт в Coverage.cmake
    if(BINORIQ_COVERAGE_TEST_ENV)
        list(APPEND BINORIQ_TEST_PROPERTIES ENVIRONMENT "${BINORIQ_COVERAGE_TEST_ENV}")
    endif()
endif()

include(GoogleTest)

#* PRE_TEST: список тестов строится перед запуском ctest, а не после сборки.
gtest_discover_tests(unit_tests DISCOVERY_MODE PRE_TEST
    NO_PRETTY_VALUES
    ${BINORIQ_TEST_PROPERTIES}
)

#* CLI-контракт проверяется и на бинарнике: коды возврата и JSON в stdout
#* (docs/dev/cmake.md, часть 7.6). fixture — обычный каталог в tests, без
#* приготовления; regex без кавычек, они плохо выживают через add_test
add_test(NAME cli-ok-tree
    COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:binoriq_cli>
            -DARGS=${CMAKE_CURRENT_SOURCE_DIR}/cli/fixture
            -DEXPECT_RC=0
            -DEXPECT_OUT=status.*ok
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/run_cli.cmake)

add_test(NAME cli-bad-input
    COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:binoriq_cli>
            -DARGS=/nonexistent
            -DEXPECT_RC=2
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/run_cli.cmake)

add_test(NAME cli-no-args
    COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:binoriq_cli>
            -DEXPECT_RC=2
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/run_cli.cmake)

if(BINORIQ_TEST_PROPERTIES)
    set_tests_properties(cli-ok-tree cli-bad-input cli-no-args
        ${BINORIQ_TEST_PROPERTIES})
endif()
