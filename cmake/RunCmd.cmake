#* Запускает команду и пишет её stdout в файл. Нужен для llvm-cov export,
#* у которого нет опции файла. В COMMAND цели с VERBATIM знак «>» уходит
#* программе обычным символом, перенаправить вывод там нельзя.
#*
#* Вход (-D до -P):
#*   CMD - команда списком, сначала программа, затем аргументы по одному
#*   OUT - файл для stdout
execute_process(COMMAND ${CMD}
    OUTPUT_FILE ${OUT}
    COMMAND_ERROR_IS_FATAL ANY)