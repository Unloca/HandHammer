cmake_minimum_required(VERSION 3.16)
project(eval_lab CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(eval_lab
    src/lab.cpp
    src/text.cpp
    src/tokenizer.cpp
    src/calculator.cpp
    src/inventory.cpp
    src/stats.cpp
    src/contacts.cpp
    src/reporting.cpp
)
target_include_directories(eval_lab PUBLIC src)

add_executable(lab_test tests/lab_test.cpp)
target_link_libraries(lab_test PRIVATE eval_lab)

add_executable(text_test tests/text_test.cpp)
target_link_libraries(text_test PRIVATE eval_lab)

add_executable(calculator_test tests/calculator_test.cpp)
target_link_libraries(calculator_test PRIVATE eval_lab)

add_executable(inventory_test tests/inventory_test.cpp)
target_link_libraries(inventory_test PRIVATE eval_lab)

add_executable(stats_test tests/stats_test.cpp)
target_link_libraries(stats_test PRIVATE eval_lab)

add_executable(contacts_test tests/contacts_test.cpp)
target_link_libraries(contacts_test PRIVATE eval_lab)

add_executable(reporting_test tests/reporting_test.cpp)
target_link_libraries(reporting_test PRIVATE eval_lab)

enable_testing()

set(EVAL_TASKS
    task_add
    task_clamp
    task_palindrome
    task_gcd
    task_reverse
    task_vowels
    task_binary_search
    task_fib
    task_average
    task_max
    text_roundtrip
    text_config
    text_normalize
    calc_basic
    calc_precedence
    calc_tokenizer
    inv_report
    stats_median
    contacts_phone
    contacts_parse
    contacts_format
    report_summary
)

foreach(name IN LISTS EVAL_TASKS)
    if(name MATCHES "^task_")
        add_test(NAME ${name} COMMAND lab_test ${name})
    elseif(name MATCHES "^text_")
        string(REPLACE "text_" "" scenario ${name})
        add_test(NAME ${name} COMMAND text_test ${scenario})
    elseif(name MATCHES "^calc_")
        string(REPLACE "calc_" "" scenario ${name})
        add_test(NAME ${name} COMMAND calculator_test ${scenario})
    elseif(name MATCHES "^inv_")
        string(REPLACE "inv_" "" scenario ${name})
        add_test(NAME ${name} COMMAND inventory_test ${scenario})
    elseif(name MATCHES "^stats_")
        string(REPLACE "stats_" "" scenario ${name})
        add_test(NAME ${name} COMMAND stats_test ${scenario})
    elseif(name MATCHES "^contacts_")
        string(REPLACE "contacts_" "" scenario ${name})
        add_test(NAME ${name} COMMAND contacts_test ${scenario})
    elseif(name MATCHES "^report_")
        string(REPLACE "report_" "" scenario ${name})
        add_test(NAME ${name} COMMAND reporting_test ${scenario})
    endif()
endforeach()
