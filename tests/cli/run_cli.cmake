# cmake -DCLI=<бинарник> -DARGS=<аргументы через ;> -DEXPECT_RC=<код>
#       [-DEXPECT_OUT=<регулярка>] -P run_cli.cmake
execute_process(COMMAND ${CLI} ${ARGS}
                RESULT_VARIABLE rc
                OUTPUT_VARIABLE out
                ERROR_VARIABLE  err)
if(NOT rc EQUAL EXPECT_RC)
    message(FATAL_ERROR "код возврата ${rc}, ожидали ${EXPECT_RC}\nstdout:\n${out}\nstderr:\n${err}")
endif()
if(DEFINED EXPECT_OUT AND NOT out MATCHES "${EXPECT_OUT}")
    message(FATAL_ERROR "stdout не совпал с '${EXPECT_OUT}':\n${out}")
endif()
