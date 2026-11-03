include_guard(GLOBAL)

option(BINORIQ_PRINT_FLAGS "Печатать конфигурацию сборки при настройке" ON)

#* Вызывать в конце корневого CMakeLists: функция читает свойства целей,
#* значит цели к этому моменту должны существовать. Цели передаются аргументами
function(binoriq_print_flags)
    if(CMAKE_CONFIGURATION_TYPES)
        set(configs ${CMAKE_CONFIGURATION_TYPES})
    else()
        set(configs ${CMAKE_BUILD_TYPE})
    endif()

    message(STATUS "")
    message(STATUS "=============== BINORIQ: конфигурация сборки ===============")
    message(STATUS "Компилятор:       ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
    message(STATUS "Исполняемый файл: ${CMAKE_CXX_COMPILER}")
    message(STATUS "Расширения GNU:   ${CMAKE_CXX_EXTENSIONS}")
    message(STATUS "Генератор:        ${CMAKE_GENERATOR}")
    message(STATUS "Каталог сборки:   ${PROJECT_BINARY_DIR}")

    if(CMAKE_CONFIGURATION_TYPES)
        list(JOIN CMAKE_CONFIGURATION_TYPES " " configs_line)
        message(STATUS "Конфигурации:     ${configs_line}")
    else()
        message(STATUS "Тип сборки:       ${CMAKE_BUILD_TYPE}")
    endif()

    message(STATUS "--- Флаги компиляции ---")
    message(STATUS "  общие:          ${CMAKE_CXX_FLAGS}")

    foreach(cfg IN LISTS configs)
        string(TOUPPER ${cfg} cfg_upper)
        message(STATUS "  ${cfg}:")
        message(STATUS "      ${CMAKE_CXX_FLAGS_${cfg_upper}}")
    endforeach()

    message(STATUS "--- Опции проекта ---")
    message(STATUS "  BINORIQ_WARNINGS_AS_ERRORS: ${BINORIQ_WARNINGS_AS_ERRORS}")
    message(STATUS "  BINORIQ_PRINT_FLAGS:        ${BINORIQ_PRINT_FLAGS}")

    message(STATUS "--- Покрытие ---")

    if(BINORIQ_COVERAGE_SUPPORTED)
        list(JOIN BINORIQ_COVERAGE_COMMAND " " coverage_line)
        list(JOIN BINORIQ_COVERAGE_CLEAN_COMMAND " " clean_line)

        message(STATUS "  отчёт:          ${coverage_line}")
        message(STATUS "  очистка:        ${clean_line}")
        message(STATUS "  окружение:      ${BINORIQ_COVERAGE_TEST_ENV}")
    else()
        message(STATUS "  не поддержано для ${CMAKE_CXX_COMPILER_ID}")
    endif()

    foreach(target IN LISTS ARGN)
        if(NOT TARGET ${target})
            message(WARNING "binoriq_print_flags: цели ${target} не существует")
            continue()
        endif()

        message(STATUS "--- Цель ${target} ---")

        get_target_property(features ${target} INTERFACE_COMPILE_FEATURES)

        if(features)
            list(JOIN features " " features_line)
            message(STATUS "  стандарт:       ${features_line}")
        endif()

        #* В COMPILE_OPTIONS лежит всё, что повесили на цель: предупреждения
        #* из Warnings.cmake и флаги покрытия из Coverage.cmake
        get_target_property(options ${target} COMPILE_OPTIONS)

        if(options)
            list(JOIN options " " options_line)
            message(STATUS "  опции:          ${options_line}")
        endif()

        get_target_property(link_options ${target} LINK_OPTIONS)

        if(link_options)
            list(JOIN link_options " " link_options_line)
            message(STATUS "  линковка:       ${link_options_line}")
        endif()

        #* Цель, которой опции не вешали напрямую, получает их при линковке:
        #* target_compile_options(... PUBLIC ...) кладёт набор в
        #* INTERFACE_COMPILE_OPTIONS библиотеки, а не в свойства цели
        get_target_property(links ${target} LINK_LIBRARIES)

        if(links)
            list(JOIN links " " links_line)
            message(STATUS "  линкуется с:    ${links_line}")

            if(NOT options)
                message(STATUS "  опции:          наследуются от библиотек выше")
            endif()
        endif()
    endforeach()

    message(STATUS "==========================================================")
    message(STATUS "")
endfunction()
