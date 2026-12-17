cmake_minimum_required(VERSION 3.13)
project(vthread LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 98)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(VTHREAD_BUILD_TESTS "Build vthread tests" ON)
option(VTHREAD_BUILD_EXAMPLES "Build vthread examples" ON)
option(VTHREAD_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(VTHREAD_ENABLE_COVERAGE "Build with coverage instrumentation" OFF)
option(VTHREAD_SANITIZE_ADDRESS "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(VTHREAD_SANITIZE_THREAD "Build with ThreadSanitizer" OFF)

if(VTHREAD_SANITIZE_ADDRESS AND VTHREAD_SANITIZE_THREAD)
    message(FATAL_ERROR "AddressSanitizer and ThreadSanitizer cannot be combined")
endif()

if(VTHREAD_SANITIZE_ADDRESS OR VTHREAD_SANITIZE_THREAD)
    if(MSVC)
        if(VTHREAD_SANITIZE_ADDRESS)
            add_compile_options(/fsanitize=address)
            add_link_options(/fsanitize=address)
        else()
            message(FATAL_ERROR "ThreadSanitizer is not supported by this MSVC configuration")
        endif()
    else()
        if(VTHREAD_SANITIZE_ADDRESS)
            add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
            add_link_options(-fsanitize=address,undefined)
        endif()
        if(VTHREAD_SANITIZE_THREAD)
            add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -g)
            add_link_options(-fsanitize=thread)
        endif()
    endif()
endif()


function(vthread_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(VTHREAD_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        include(CheckCXXCompilerFlag)

        set(vthread_warnings
            -Wall
            -Wextra
            -Wpedantic
            -Wconversion
            -Wsign-conversion
            -Wshadow
            -Wold-style-cast
            -Wcast-qual
            -Wcast-align
            -Wformat=2
            -Wundef
            -Wnon-virtual-dtor
            -Woverloaded-virtual
            -Wnull-dereference
            -Wdouble-promotion
            -Wfloat-equal
            -Wswitch-enum
            -Wzero-as-null-pointer-constant
            -Wpointer-arith
            -Wwrite-strings
            -Wredundant-decls
            -Wstrict-aliasing=2
            -Wmissing-declarations
            -Wmissing-field-initializers
            -Wimplicit-fallthrough=5
            -Wduplicated-cond
            -Wduplicated-branches
            -Wlogical-op
        )

        foreach(flag IN LISTS vthread_warnings)
            string(MAKE_C_IDENTIFIER "${flag}" flag_id)
            check_cxx_compiler_flag("${flag}" VTHREAD_HAS_${flag_id})
            if(VTHREAD_HAS_${flag_id})
                target_compile_options(${target} PRIVATE ${flag})
            endif()
        endforeach()

        if(VTHREAD_WARNINGS_AS_ERRORS)
            check_cxx_compiler_flag("-Werror" VTHREAD_HAS_WERROR)
            if(VTHREAD_HAS_WERROR)
                target_compile_options(${target} PRIVATE -Werror)
            endif()
        endif()
    endif()
endfunction()

add_library(vthread STATIC
    src/runtime.cpp
    src/pool.cpp
    src/timer_service.cpp
    src/vthread.cpp
    src/timer.cpp
)

target_include_directories(vthread PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# C++98 实现依赖：cxx14 1.1.0 等效库（header-only）。默认指向同级 cxx14-on-cxx98，
# 可用 -DVTHREAD_CXX14_INCLUDE_DIR=... 覆盖。
if(NOT DEFINED VTHREAD_CXX14_INCLUDE_DIR)
    set(VTHREAD_CXX14_INCLUDE_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/../cxx14-on-cxx98/include")
endif()
if(NOT EXISTS "${VTHREAD_CXX14_INCLUDE_DIR}/cxx14/cxx14.hpp")
    message(FATAL_ERROR
        "cxx14 头目录无效：${VTHREAD_CXX14_INCLUDE_DIR}（请设置 VTHREAD_CXX14_INCLUDE_DIR）")
endif()
target_include_directories(vthread SYSTEM PUBLIC "${VTHREAD_CXX14_INCLUDE_DIR}")

find_package(Threads REQUIRED)
target_link_libraries(vthread PUBLIC Threads::Threads)

vthread_set_warnings(vthread)

if(VTHREAD_ENABLE_COVERAGE)
    if(MSVC)
        message(WARNING "Coverage option is intended for GCC/Clang builds")
    else()
        target_compile_options(vthread PRIVATE --coverage)
        target_link_options(vthread PRIVATE --coverage)
    endif()
endif()

if(VTHREAD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(VTHREAD_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
