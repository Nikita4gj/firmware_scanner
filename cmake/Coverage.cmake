include_guard(GLOBAL)

include(BuildTypes)

#* Покрытие. У GCC и Clang разные флаги, разные инструменты и разный формат
#* сырых данных, поэтому ветки независимы. Наружу обе отдают один набор имён,
#* и остальной проект о различиях не знает:
#*   BINORIQ_COVERAGE_SUPPORTED     - FALSE, если компилятор не поддержан
#*   BINORIQ_COVERAGE_DIR           - куда складываются файлы покрытия в дереве сборки
#*   BINORIQ_COVERAGE_JSON          - сводка по файлам, её пишет команда отчёта,
#*                                  а читает CoverageCheck.cmake
#*   BINORIQ_COVERAGE_INSTR         - формат сводки: gcovr или llvm
#*   BINORIQ_COVERAGE_COMMAND       - команды цели отчёта
#*   BINORIQ_COVERAGE_CLEAN_COMMAND - чем удалить данные прошлого прогона
#*   BINORIQ_COVERAGE_TEST_ENV      - окружение прогона тестов, может быть пустым
set(BINORIQ_COVERAGE_SUPPORTED TRUE)
set(BINORIQ_COVERAGE_DIR ${PROJECT_BINARY_DIR}/coverage)
set(BINORIQ_COVERAGE_JSON ${BINORIQ_COVERAGE_DIR}/coverage_summary.json)

#* Сколько процентов строк должно быть покрыто в каждом файле (docs/roadmap.md)
set(BINORIQ_COVERAGE_MIN "80")
#* Файлы, которые не проверяются по порогу. Пути от корня проекта,
#* рядом с каждым записана причина.
set(BINORIQ_COVERAGE_EXEMPT "")

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(BINORIQ_COVERAGE_INSTR "gcovr")
    #* --coverage включает -fprofile-arcs -ftest-coverage и -lgcov,
    #* -fprofile-abs-path пишет в .gcno абсолютные
    #* пути, иначе gcovr угадывает каталог компиляции и иногда не угадывает.
    set(BINORIQ_COVERAGE_FLAGS --coverage -fprofile-abs-path)

    #* Фильтры относительные: gcovr отсчитывает их от текущего каталога процесса,
    #* а coverage-report запускается из корня проекта (WORKING_DIRECTORY).
    #* Абсолютные не годятся: путь вставляется в регулярку без экранирования,
    #* и «+» или «(» в пути к проекту молча обнуляют отчёт.
    set(BINORIQ_GCOVR_ARGS
        "--merge-lines"
        "--exclude-throw-branches"
        "--exclude-unreachable-branches"
        "--merge-mode-functions=separate"
        "-f" "src/"
        "-f" "include/"
        #* Режет обход дерева до запуска gcov
        "--exclude-directories" ".*_deps.*"
        #* Сводка для CoverageCheck.cmake. Путь пишется только после
        #* --json-summary. У --json-summary-pretty аргумента нет, и путь
        #* после него gcovr принял бы за каталог, где искать .gcda.
        "--json-summary" ${BINORIQ_COVERAGE_JSON}
        "--json-summary-pretty"
        #* Таблица в stdout. Как только задан любой другой отчёт, текстовый
        #* сам не печатается, поэтому --txt указан явно.
        "--txt" 
    )

    set(BINORIQ_COVERAGE_COMMAND
        #* Каталог под --json-summary gcovr сам не создаёт:
        #* «Could not create output file».
        COMMAND ${CMAKE_COMMAND} -E make_directory ${BINORIQ_COVERAGE_DIR}
        #* Путь поиска - своя сборка: без него gcovr обходит всё дерево от
        #* WORKING_DIRECTORY и подхватывает .gcno/.gcda чужих сборок.
        #* Стоит до BINORIQ_GCOVR_ARGS: после --txt его приняли бы за файл отчёта.
        COMMAND gcovr -r ${PROJECT_SOURCE_DIR} ${PROJECT_BINARY_DIR} ${BINORIQ_GCOVR_ARGS}
    )

    #* .gcda лежат рядом с объектниками, одной директории для них нет:
    #* удаляем через find
    set(BINORIQ_COVERAGE_CLEAN_COMMAND find ${PROJECT_BINARY_DIR} -name "*.gcda" -delete)

elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    set(BINORIQ_COVERAGE_INSTR "llvm")
    #* LLVM кладёт счётчики в код, а карту покрытия в секцию __llvm_covmap
    #* самого бинарника. Считает он регионы, строки выводятся из них.
    set(BINORIQ_COVERAGE_FLAGS -fprofile-instr-generate -fcoverage-mapping)

    set(BINORIQ_PROFRAW_DIR   ${BINORIQ_COVERAGE_DIR}/raw)
    set(BINORIQ_PROFDATA_FILE ${BINORIQ_COVERAGE_DIR}/report.profdata)

    #* Аргументы, общие для report и export. Файлы вне src/ и include/
    #* (gtest в _deps) llvm-cov отбрасывает сам.
    set(BINORIQ_LLVM_ARGS
        $<TARGET_FILE:unit_tests>
        -object $<TARGET_FILE:binoriq_cli>
        -instr-profile=${BINORIQ_PROFDATA_FILE}
        ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/include
    )

    #* Для -DCMD склеиваем аргументы через $<SEMICOLON>. Вложенных списков
    #* в CMake нет, и обычные «;» внутри элемента BINORIQ_COVERAGE_COMMAND
    #* при подстановке в цель разрезали бы -DCMD на части. $<SEMICOLON>
    #* становится «;» только при генерации, когда аргументы уже разделены.
    #* report получает исходный список.
    list(JOIN BINORIQ_LLVM_ARGS "$<SEMICOLON>" llvm_args)

    #* Три команды по порядку: merge переводит сырые .profraw в индексированный
    #* .profdata (llvm-cov сырые не читает), report печатает таблицу, export
    #* пишет сводку. У export нет опции файла, только stdout, поэтому он
    #* запускается через RunCmd.cmake.
    set(BINORIQ_COVERAGE_COMMAND
        COMMAND llvm-profdata merge ${BINORIQ_PROFRAW_DIR} -o ${BINORIQ_PROFDATA_FILE}
        COMMAND llvm-cov report ${BINORIQ_LLVM_ARGS}
        COMMAND ${CMAKE_COMMAND} 
        -DOUT=${BINORIQ_COVERAGE_JSON}
        "-DCMD=llvm-cov$<SEMICOLON>export$<SEMICOLON>-summary-only$<SEMICOLON>${llvm_args}"
        -P ${PROJECT_SOURCE_DIR}/cmake/RunCmd.cmake
    )

    set(BINORIQ_COVERAGE_CLEAN_COMMAND ${CMAKE_COMMAND} -E rm -rf ${BINORIQ_PROFRAW_DIR})

    #* %p подставляет pid. Каждый тест-кейс идёт отдельным процессом,
    #* и без шаблона следующий перезаписал бы файл предыдущего.
    set(BINORIQ_COVERAGE_TEST_ENV "LLVM_PROFILE_FILE=${BINORIQ_PROFRAW_DIR}/cov-%p.profraw")
else()
    set(BINORIQ_COVERAGE_SUPPORTED FALSE)
    message(WARNING "Покрытие не поддержано для ${CMAKE_CXX_COMPILER_ID}")

endif()

#* Навешивает флаги покрытия на цель через PUBLIC, 
#* тем самым "распространяя" покрытие.
#* Делаем не через глобальный флаг, чтобы чуджой код не инструментировался
function(binoriq_enable_coverage target)
    target_compile_options(${target} PUBLIC $<$<CONFIG:Coverage>:${BINORIQ_COVERAGE_FLAGS}>)
    target_link_options(${target} PUBLIC $<$<CONFIG:Coverage>:${BINORIQ_COVERAGE_FLAGS}>)
endfunction()

#* Объявляет цель coverage-report. Аргументы - цели, чьи бинарники нужны
#* отчёту, они собираются раньше него.
function(binoriq_add_coverage_report)
    #* Цель создаётся и без поддержки, чтобы сборка падала с понятной
    #* причиной. Иначе пресет coverage-report упал бы на «unknown target».
    if(NOT BINORIQ_COVERAGE_SUPPORTED)
        message(WARNING "Покрытие не поддержано для ${CMAKE_CXX_COMPILER_ID}")

        add_custom_target(coverage-report
            COMMAND ${CMAKE_COMMAND} -E echo "Покрытие не поддержано для ${CMAKE_CXX_COMPILER_ID}"
            COMMAND ${CMAKE_COMMAND} -E false
        )
        return()
    endif()

    foreach(dep IN LISTS ARGN)
        if(NOT TARGET ${dep})
            message(FATAL_ERROR "Переданная зависимость \"${dep}\" не является целью")
        endif()
    endforeach()

    #* Сначала команды отчёта печатают таблицу и пишут сводку, затем
    #* CoverageCheck.cmake проверяет порог по каждому файлу.
    #* Без VERBATIM «;» в -DEXEMPT и -DCMD дойдёт до оболочки и оборвёт команду.
    #* От WORKING_DIRECTORY gcovr отсчитывает относительные фильтры.
    add_custom_target(coverage-report
        ${BINORIQ_COVERAGE_COMMAND}
        COMMAND ${CMAKE_COMMAND}
        -DMIN=${BINORIQ_COVERAGE_MIN}
        -DJSON=${BINORIQ_COVERAGE_JSON}
        -DFORMAT=${BINORIQ_COVERAGE_INSTR}
        "-DEXEMPT=${BINORIQ_COVERAGE_EXEMPT}"
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -P ${PROJECT_SOURCE_DIR}/cmake/CoverageCheck.cmake
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        VERBATIM
    )

    add_dependencies(coverage-report ${ARGN})
endfunction()
