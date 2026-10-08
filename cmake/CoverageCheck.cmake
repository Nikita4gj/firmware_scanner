#* Проверяет, что в каждом файле покрыто не меньше MIN процентов строк.
#* Запускается из цели coverage-report после того, как отчёт записал
#* JSON-сводку.
#*
#* Вход (-D до -P):
#*   JSON       - путь к сводке
#*   FORMAT     - gcovr или llvm, у них разная структура сводки
#*   SOURCE_DIR - корень проекта, от него считаются пути
#*   MIN        - порог в процентах строк
#*   EXEMPT     - список файлов от корня, которые не проверяются
cmake_minimum_required(VERSION 3.25...3.31)

if(NOT EXISTS ${JSON})
    message(FATAL_ERROR "Нет JSON-сводки покрытия: ${JSON}\n"
                        "Её пишет команда отчёта перед проверкой.")
endif()

#* Форматы различаются только путями внутри JSON. Путь задан списком
#* ключей, и без кавычек он раскрывается в отдельные аргументы string(JSON).
if(FORMAT STREQUAL "gcovr")
    set(file_at files)
    set(precentage_at line_percent)
elseif(FORMAT STREQUAL "llvm")
    set(file_at data 0 files)
    set(precentage_at summary lines percent)
else()
    message(FATAL_ERROR "Неизвестный формат сводки: \"${FORMAT}\". "
                        "Ожидается gcovr или llvm.")
endif()

file(READ "${JSON}" json)

string(JSON number_of_files LENGTH "${json}" ${file_at})

#* Пустая сводка значит, что фильтры отчёта ничего не нашли. Без проверки
#* foreach(RANGE 0 -1) всё равно зашёл бы в цикл с нулевым индексом
#* и упал на GET.
if(NOT number_of_files)
    message(FATAL_ERROR "В сводке нет ни одного файла: ${JSON}\n"
                        "Фильтры отчёта ничего не нашли.")
endif()

math(EXPR max_index "${number_of_files} - 1")

set(coverage_check_fails FALSE)
set(coverage_fail_files "")

foreach(i RANGE 0 ${max_index})
    
    string(JSON file_name GET "${json}" ${file_at} ${i} filename)
    string(JSON covr_persent GET "${json}" ${file_at} ${i} ${precentage_at})

    #* gcovr пишет пути от корня проекта (-r), у llvm они абсолютные.
    #* ABSOLUTE_PATH достраивает только относительные и берёт базой
    #* SOURCE_DIR, а не текущий каталог. RELATIVE_PATH приводит оба формата
    #* к виду src/..., как в EXEMPT.
    cmake_path(ABSOLUTE_PATH file_name BASE_DIRECTORY ${SOURCE_DIR} NORMALIZE OUTPUT_VARIABLE file_name)
    file(RELATIVE_PATH file_name ${SOURCE_DIR} ${file_name})

    #* Исключения печатаем, чтобы о них не забыли
    if(file_name IN_LIST EXEMPT)
        message(STATUS "Покрытие: ${file_name} (${covr_persent}%) исключён из проверки")
        continue()
    endif()

    if(${covr_persent} LESS ${MIN})
        set(coverage_check_fails TRUE)
        list(APPEND coverage_fail_files "${covr_persent}%  ${file_name}")
    endif()
endforeach()

if(coverage_check_fails)
    list(JOIN coverage_fail_files "\n    " output_str_files)
    message(FATAL_ERROR "Покрытие строк ниже ${MIN}%:\n    ${output_str_files}")
endif()

message(STATUS "Покрытие: все проверенные файлы не ниже ${MIN}% по строкам")
