# Тестовые ELF эталона

`libfixture.so` и `libfixture_nostd.so` — те же библиотеки, на которых проверяется
`ElfFile` в C++. Исходник один: `tests/elf_tests/fixtures/libfixture.cpp` и скрипт
версий `libfixture.map` в корне репозитория. Флаги те же, что в `tests/CMakeLists.txt`.

C++ собирает их при каждой сборке. Эталон на macOS собрать ELF не может, поэтому
готовые файлы лежат здесь. Собраны под aarch64 (Linux, g++ 13.3 из Ubuntu 24.04).
От архитектуры зависит версия glibc у импортов: здесь `GLIBC_2.17`, на x86_64 была бы
`GLIBC_2.2.5`. Остальное (NEEDED, SONAME, экспорты и их версии) от архитектуры не зависит.

Пересобрать (из корня репозитория, нужен Docker; на Mac с Apple Silicon образ
и так aarch64):

```sh
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src ubuntu:24.04 sh -c '
  apt-get update -qq && apt-get install -y -qq --no-install-recommends g++ >/dev/null
  F=tests/elf_tests/fixtures; D=reference/tests/data
  g++ -fPIC -shared -Wl,--as-needed -Wl,-soname,libfixture.so.1 \
      -Wl,--version-script=$F/libfixture.map -o $D/libfixture.so $F/libfixture.cpp
  g++ -fPIC -shared -nostdlib -o $D/libfixture_nostd.so $F/libfixture.cpp'
```
