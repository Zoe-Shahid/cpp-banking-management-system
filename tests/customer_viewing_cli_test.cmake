if(NOT DEFINED PROGRAM)
    message(FATAL_ERROR "PROGRAM must point to the banking-system executable")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef test_id)
set(test_directory "${CMAKE_CURRENT_BINARY_DIR}/customer-viewing-${test_id}")
file(MAKE_DIRECTORY "${test_directory}")

macro(fail_test message_text)
    file(REMOVE_RECURSE "${test_directory}")
    message(FATAL_ERROR "${message_text}")
endmacro()

set(first_run_input "${test_directory}/first-run.txt")
file(WRITE "${first_run_input}"
    "1\nAlice Example\nalice@example.test\n"
    "1\nBob Example\nbob@example.test\n"
    "2\n1\n2\n1\n"
    "8\n9\n1\n9\n2\n9\n999\n9\nnot-an-id\n"
    "10\n1\nAlice Updated\nalice.updated@example.test\n9\n1\n10\n999\n0\n")

execute_process(
    COMMAND "${PROGRAM}"
    INPUT_FILE "${first_run_input}"
    WORKING_DIRECTORY "${test_directory}"
    RESULT_VARIABLE first_result
    OUTPUT_VARIABLE first_output
    ERROR_VARIABLE first_error
)
if(NOT first_result EQUAL 0)
    fail_test("First CLI run failed (${first_result}): ${first_error}")
endif()

foreach(expected
        "Customer 1 | Alice Example | alice@example.test"
        "Customer 2 | Bob Example | bob@example.test"
        "Customer ID: 1"
        "Full name: Alice Example"
        "Email address: alice@example.test"
        "Account 1 | Balance $0.00"
        "Account 2 | Balance $0.00"
        "This customer has no accounts."
        "Customer was not found."
        "Enter a valid positive numeric ID."
        "Customer details updated."
        "Full name: Alice Updated"
        "Email address: alice.updated@example.test")
    string(FIND "${first_output}" "${expected}" found_at)
    if(found_at EQUAL -1)
        fail_test("CLI output did not contain '${expected}'. Output: ${first_output}")
    endif()
endforeach()

set(second_run_input "${test_directory}/second-run.txt")
file(WRITE "${second_run_input}" "9\n1\n0\n")
execute_process(
    COMMAND "${PROGRAM}"
    INPUT_FILE "${second_run_input}"
    WORKING_DIRECTORY "${test_directory}"
    RESULT_VARIABLE second_result
    OUTPUT_VARIABLE second_output
    ERROR_VARIABLE second_error
)
if(NOT second_result EQUAL 0)
    fail_test("Reload CLI run failed (${second_result}): ${second_error}")
endif()

foreach(expected "Customer ID: 1" "Alice Updated" "alice.updated@example.test"
        "Account 1 | Balance $0.00" "Account 2 | Balance $0.00")
    string(FIND "${second_output}" "${expected}" found_at)
    if(found_at EQUAL -1)
        fail_test("Reloaded CLI output did not contain '${expected}'. Output: ${second_output}")
    endif()
endforeach()

file(REMOVE_RECURSE "${test_directory}")
message(STATUS "Customer listing, lookup, account display, validation, and reload passed.")
