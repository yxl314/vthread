function(vthread_add_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE vthread)
    vthread_set_warnings(${name})

    if(VTHREAD_ENABLE_COVERAGE AND NOT MSVC)
        target_compile_options(${name} PRIVATE --coverage)
        target_link_options(${name} PRIVATE --coverage)
    endif()

    add_test(NAME ${name} COMMAND ${name})
endfunction()

vthread_add_test(vthread_unit_tests unit/test_unit.cpp)
vthread_add_test(vthread_integration_tests integration/test_integration.cpp)
vthread_add_test(vthread_shutdown_tests integration/test_shutdown.cpp)
vthread_add_test(vthread_default_runtime_tests unit/test_default_runtime.cpp)
vthread_add_test(vthread_aging_tests integration/test_aging.cpp)
vthread_add_test(vthread_weighted_tests integration/test_weighted.cpp)
vthread_add_test(vthread_timer_overlap_tests integration/test_timer_overlap.cpp)
vthread_add_test(vthread_blocked_producers_tests integration/test_blocked_producers.cpp)
vthread_add_test(vthread_timer_destructor_tests integration/test_timer_destructor.cpp)
vthread_add_test(vthread_regression_tests integration/test_regressions.cpp)
vthread_add_test(vthread_shutdown_before_init_tests integration/test_shutdown_before_init.cpp)

set_tests_properties(
    vthread_unit_tests
    vthread_default_runtime_tests
    PROPERTIES
        LABELS "unit"
        PROCESSORS 1
        PROCESSOR_AFFINITY TRUE
)

set_tests_properties(
    vthread_integration_tests
    vthread_shutdown_tests
    vthread_aging_tests
    vthread_weighted_tests
    vthread_timer_overlap_tests
    vthread_blocked_producers_tests
    vthread_timer_destructor_tests
    vthread_regression_tests
    vthread_shutdown_before_init_tests
    PROPERTIES
        LABELS "integration"
        PROCESSORS 1
        PROCESSOR_AFFINITY TRUE
)
