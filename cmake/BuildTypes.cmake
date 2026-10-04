get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)

#* Мультиконфиг (Ninja Multi-Config) выбирает конфигурацию при сборке,
#* одиночный генератор при настройке
if(is_multi_config)
    set(CMAKE_CONFIGURATION_TYPES Debug Release Asan Coverage)
elseif(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Тип сборки" FORCE)
endif()

set(CMAKE_CXX_FLAGS_ASAN "-Og -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all")
set(CMAKE_CXX_FLAGS_DEBUG "-g3 -O0")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_COVERAGE "-O0 -g")

#* Покрытие. У GCC и Clang разные флаги, разные инструменты и разный формат
#* сырых данных, поэтому ветки независимы. Наружу обе отдают один набор имён,
#* и остальной проект о различиях не знает:
#*   OTSOS_COVERAGE_COMMAND       — команды цели отчёта
#*   OTSOS_COVERAGE_CLEAN_COMMAND — чем удалить данные прошлого прогона
#*   OTSOS_COVERAGE_TEST_ENV      — окружение прогона тестов, может быть пустым

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    #* --coverage включает -fprofile-arcs -ftest-coverage и -lgcov, 
    #* -fprofile-abs-path пишет в .gcno абсолютные
    #* пути, иначе gcovr угадывает каталог компиляции и иногда не угадывает.
    string(APPEND CMAKE_CXX_FLAGS_COVERAGE " --coverage -fprofile-abs-path")

    #* Фильтры абсолютные, так как относительные gcovr отсчитывает от текущего 
    #* каталога процесса, а не от --root, и отчёт молча выходит пустым.
    set(OTSOS_GCOVR_ARGS
        "-f" "src/"
        "-f" "include/"
        #* Режет обход дерева до запуска gcov
        "--exclude-directories" ".*_deps.*"
    )

    set(OTSOS_COVERAGE_COMMAND
        COMMAND gcovr -r ${PROJECT_SOURCE_DIR} ${OTSOS_GCOVR_ARGS}
    )

    #* .gcda лежат рядом с объектниками, одной директории для них нет, 
    #* удаляем через find
    set(OTSOS_COVERAGE_CLEAN_COMMAND find ${PROJECT_BINARY_DIR} -name "*.gcda" -delete)

elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    #* Родная модель LLVM: счётчики в коде плюс карта покрытия в секции
    #* __llvm_covmap самого бинарника. Считает регионы, а не строки.
    string(APPEND CMAKE_CXX_FLAGS_COVERAGE " -fprofile-instr-generate -fcoverage-mapping")

    set(OTSOS_PROFRAW_DIR   ${PROJECT_BINARY_DIR}/coverage/raw)
    set(OTSOS_PROFDATA_FILE ${PROJECT_BINARY_DIR}/coverage/report.profdata)

    #* Две команды по порядку: merge переводит сырые .profraw в индексированный
    #* .profdata (llvm-cov сырые не читает), затем строится отчёт.
    set(OTSOS_COVERAGE_COMMAND
        COMMAND llvm-profdata merge ${OTSOS_PROFRAW_DIR} -o ${OTSOS_PROFDATA_FILE}
        COMMAND llvm-cov report $<TARGET_FILE:unit_tests>
                -object $<TARGET_FILE:otsos_cli>
                -instr-profile=${OTSOS_PROFDATA_FILE}
                ${PROJECT_SOURCE_DIR}/src
    )

    set(OTSOS_COVERAGE_CLEAN_COMMAND ${CMAKE_COMMAND} -E rm -rf ${OTSOS_PROFRAW_DIR})

    #* %p — pid: каждый тест-кейс это отдельный процесс, и без шаблона
    #* следующий перезаписал бы файл предыдущего.
    set(OTSOS_COVERAGE_TEST_ENV "LLVM_PROFILE_FILE=${OTSOS_PROFRAW_DIR}/cov-%p.profraw")

endif()

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
