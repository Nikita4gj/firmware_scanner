include_guard(GLOBAL)

get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)

#* Мультиконфиг (Ninja Multi-Config) выбирает конфигурацию при сборке,
#* одиночный генератор при настройке
if(is_multi_config)
    set(CMAKE_CONFIGURATION_TYPES Debug Release Asan Coverage)
elseif(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Тип сборки" FORCE)
endif()

set(CMAKE_CXX_FLAGS_DEBUG "-g3 -O0")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_ASAN "-Og -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all")
set(CMAKE_CXX_FLAGS_COVERAGE "-O0 -g")

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

#* Clang пишет в предкомпилированный заголовок время изменения заголовков,
#* а после checkout оно каждый раз новое: PCH отличается, и ccache
#* промахивается на всех файлах, которые его подключают. Сейчас PCH есть
#* у LIEF. Модуль подключается до add_subdirectory, поэтому флаг
#* достаётся всем целям, включая зависимости из FetchContent.
#* CMAKE_CXX_FLAGS только для C++: C-файлы LIEF может собирать gcc,
#* а он -Xclang не знает
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    string(APPEND CMAKE_CXX_FLAGS " -Xclang -fno-pch-timestamp")
endif()
