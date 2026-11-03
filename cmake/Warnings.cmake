include_guard(GLOBAL)

#* Предупреждения по умолчанию считаются ошибками
option(BINORIQ_WARNINGS_AS_ERRORS "Предупреждения как ошибки" ON)

function(binoriq_add_warnings target) #* вешает набор предупреждений на цель
    target_compile_options(${target} PUBLIC
        -Wall -Wextra
        -Wimplicit-fallthrough
        -Wpedantic -Wconversion
        -Wold-style-cast -Wshadow
        -Wcast-align -Wfloat-equal
        -Wdouble-promotion -Wcast-qual
        -Woverloaded-virtual -Wformat=2
        -Wzero-as-null-pointer-constant
        -Wnon-virtual-dtor -Wnull-dereference
        -Wsuggest-override -Wmisleading-indentation
        #* Генераторное выражение: эти флаги знает только GCC, у clang их нет
        $<$<CXX_COMPILER_ID:GNU>:-Wnoexcept -Wuseless-cast -Wduplicated-cond -Wlogical-op>)

    if(BINORIQ_WARNINGS_AS_ERRORS)
        target_compile_options(${target} PUBLIC -Werror)
    endif()
endfunction()
