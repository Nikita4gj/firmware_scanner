FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
    #* SYSTEM: заголовки gtest подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)
FetchContent_MakeAvailable(googletest)

set(OTSOS_TEST_SO_PATH ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libfixture.so)
set(OTSOS_TEST_SO_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/elf_tests/fixtures)

add_custom_command(
    OUTPUT  ${OTSOS_TEST_SO_PATH}
    DEPENDS ${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.cpp ${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.map
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
    COMMAND ${CMAKE_CXX_COMPILER} -fPIC -shared -Wl,--as-needed -Wl,-soname,libfixture.so.1
    -Wl,--version-script=${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.map
    -o ${OTSOS_TEST_SO_PATH} ${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.cpp
)

add_custom_target(
    build_fixture_so
    ALL
    DEPENDS ${OTSOS_TEST_SO_PATH}
)

#* Тот же исходник без libc, без SONAME и без скрипта версий: в файле нет
#* NEEDED и нет .gnu.version, на нём проверяется случай «у символа нет версии»
set(OTSOS_TEST_SO_NOSTD_PATH ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libfixture_nostd.so)

add_custom_command(
    OUTPUT  ${OTSOS_TEST_SO_NOSTD_PATH}
    DEPENDS ${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.cpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
    COMMAND ${CMAKE_CXX_COMPILER} -fPIC -shared -nostdlib
    -o ${OTSOS_TEST_SO_NOSTD_PATH} ${OTSOS_TEST_SO_SOURCE_DIR}/libfixture.cpp
)

add_custom_target(
    build_fixture_nostd_so
    ALL
    DEPENDS ${OTSOS_TEST_SO_NOSTD_PATH}
)

add_executable(unit_tests
    version_test.cpp
    walk_tests/list_files_tests.cpp
    utility_tests/Fd_tests.cpp
    utility_tests/file_tests.cpp
    utility_tests/FileErrors_tests.cpp
    helpers/test_dir.cpp
    helpers/printers.cpp
    elf_tests/ElfFile_tests.cpp
    elf_tests/ElfErrors_tests.cpp
    report_tests/report_path_tests.cpp
)

target_link_libraries(unit_tests PRIVATE GTest::gtest_main GTest::gmock otsos::core)

target_include_directories(unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)

target_compile_definitions(unit_tests PRIVATE
    OTSOS_LIBFIXTURE="${OTSOS_TEST_SO_PATH}"
    OTSOS_LIBFIXTURE_NOSTD="${OTSOS_TEST_SO_NOSTD_PATH}"
)

add_dependencies(unit_tests build_fixture_so build_fixture_nostd_so)

#* Данные покрытия накапливаются между прогонами: .gcda складывают счётчики,
#* а .profraw просто остаются от прошлых pid. Поэтому перед тестами их надо
#* удалять, и делает это тест-фикстура.
if(OTSOS_COVERAGE_SUPPORTED)
    add_test(NAME coverage-clean COMMAND ${OTSOS_COVERAGE_CLEAN_COMMAND})

    set_tests_properties(coverage-clean PROPERTIES
        FIXTURES_SETUP coverage-data
    )

    set(OTSOS_TEST_PROPERTIES PROPERTIES FIXTURES_REQUIRED coverage-data)

    #* Окружение задаётся здесь, а не в тестовом пресете: тогда путь к сырым
    #* данным живёт в Coverage.cmake
    if(OTSOS_COVERAGE_TEST_ENV)
        list(APPEND OTSOS_TEST_PROPERTIES ENVIRONMENT "${OTSOS_COVERAGE_TEST_ENV}")
    endif()
endif()

include(GoogleTest)

#* PRE_TEST: список тестов строится перед запуском ctest, а не после сборки.
gtest_discover_tests(unit_tests DISCOVERY_MODE PRE_TEST
    NO_PRETTY_VALUES
    ${OTSOS_TEST_PROPERTIES}
)
