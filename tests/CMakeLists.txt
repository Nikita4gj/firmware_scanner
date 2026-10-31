FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
    #* SYSTEM: заголовки gtest подключаются как системные, поэтому наши
    #* -Wall -Werror на них не распространяются
    SYSTEM)
FetchContent_MakeAvailable(googletest)

add_executable(unit_tests
    version_test.cpp
    walk_tests/list_files_tests.cpp
    utility_tests/Fd_tests.cpp
    utility_tests/file_tests.cpp
    utility_tests/FileErrors_tests.cpp
    helpers/test_dir.cpp
    elf_tests/ElfFile_tests.cpp
    elf_tests/ElfErrors_tests.cpp
    report_tests/report_path_tests.cpp
)

target_link_libraries(unit_tests PRIVATE GTest::gtest_main GTest::gmock otsos::core)

target_include_directories(unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)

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
