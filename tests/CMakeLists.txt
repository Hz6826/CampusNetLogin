set(CAMPUSNET_TEST_TARGETS
    test_srun_crypto
    test_srun_http_utils
    test_config
    test_auto_login_controller
    test_cli_and_client
)

add_executable(test_srun_crypto test_srun_crypto.cpp)
add_executable(test_srun_http_utils test_srun_http_utils.cpp)
add_executable(test_config test_config.cpp)
add_executable(test_auto_login_controller test_auto_login_controller.cpp)
add_executable(test_cli_and_client test_cli_and_client.cpp)

foreach(_target IN LISTS CAMPUSNET_TEST_TARGETS)
    set_target_properties(${_target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
    )
    target_link_libraries(${_target} PRIVATE
        CampusNetLoginCore
        Qt6::Test
    )
    add_test(NAME ${_target} COMMAND ${_target})
endforeach()

if(TARGET campusnetlogin-cli)
    target_compile_definitions(test_cli_and_client PRIVATE
        CAMPUSNET_CLI_BIN="$<TARGET_FILE:campusnetlogin-cli>"
    )
    add_dependencies(test_cli_and_client campusnetlogin-cli)
endif()
