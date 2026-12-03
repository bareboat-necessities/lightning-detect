execute_process(
    COMMAND "${PROGRAM}" --i2c-address 0x80
    RESULT_VARIABLE status
    ERROR_VARIABLE diagnostic
)
if(NOT status STREQUAL "2" OR NOT diagnostic MATCHES "--i2c-address must be between 0x01 and 0x03")
    message(FATAL_ERROR "Expected a usage error for the invalid address, got ${status}: ${diagnostic}")
endif()
