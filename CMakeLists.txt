cmake_minimum_required(VERSION 3.15)
project(TheiaMCR_C VERSION 3.5.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ==============================================================================
# Dependencies
# ==============================================================================
# The header-only spdlog library (v1.17.0, with bundled fmt 12.1.0; MIT license in include/spdlog/LICENSE)
# is included in the 'include/' folder so builds work offline on all platforms.
# When updating it, update the version in the SBOM and history.txt.
add_library(spdlog INTERFACE)
target_include_directories(spdlog INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_definitions(spdlog INTERFACE
    SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_INFO
)
# fmt 12 requires UTF-8 source/execution character sets with MSVC
target_compile_options(spdlog INTERFACE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# Map spdlog::spdlog alias to maintain backward compatibility with project files
add_library(spdlog::spdlog ALIAS spdlog)

# ==============================================================================
# Security hardening flags (CRA: applied to the library, bindings, examples and tests)
#   MSVC:      /GS (default) /sdl /guard:cf, linker ASLR/DEP/CFG/CET
#   GCC/Clang: stack protector, _FORTIFY_SOURCE (optimized builds), format checks,
#              full RELRO, non-executable stack, CET (x86-64)
# Check the built binary with dumpbin /headers /loadconfig (Windows) or checksec (Linux).
# ==============================================================================
option(THEIAMCR_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer (testing only)" OFF)

add_library(theiamcr_hardening INTERFACE)
if(MSVC)
    target_compile_options(theiamcr_hardening INTERFACE /GS /sdl /W3)
    target_link_options(theiamcr_hardening INTERFACE /DYNAMICBASE /NXCOMPAT)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_link_options(theiamcr_hardening INTERFACE /HIGHENTROPYVA /CETCOMPAT)
    endif()
    if(NOT THEIAMCR_SANITIZE)
        target_compile_options(theiamcr_hardening INTERFACE /guard:cf)
        target_link_options(theiamcr_hardening INTERFACE /guard:cf)
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(theiamcr_hardening INTERFACE
        -Wall -Wformat -Werror=format-security
        -fstack-protector-strong
        $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>,$<CONFIG:MinSizeRel>>:-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3>
    )
    if(NOT APPLE)
        target_compile_options(theiamcr_hardening INTERFACE -fstack-clash-protection)
        target_link_options(theiamcr_hardening INTERFACE
            -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
        target_compile_options(theiamcr_hardening INTERFACE -fcf-protection=full)
    endif()
endif()

if(THEIAMCR_SANITIZE)
    if(MSVC)
        # MSVC AddressSanitizer: not compatible with /RTC run-time checks or incremental linking
        string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
        target_compile_options(theiamcr_hardening INTERFACE /fsanitize=address /Zi)
        target_link_options(theiamcr_hardening INTERFACE /INCREMENTAL:NO /DEBUG)
    else()
        target_compile_options(theiamcr_hardening INTERFACE
            -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g)
        target_link_options(theiamcr_hardening INTERFACE -fsanitize=address,undefined)
    endif()
endif()

# ==============================================================================
# Core shared library
# ==============================================================================
set(SOURCES
    src/SimpleSerial.cpp
    src/TheiaMCR.cpp
    src/TheiaMCR_C.cpp
)

add_library(TheiaMCR_C SHARED ${SOURCES})

target_include_directories(TheiaMCR_C PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

set_target_properties(TheiaMCR_C PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 1
    POSITION_INDEPENDENT_CODE ON
)

if(MSVC)
    target_compile_definitions(TheiaMCR_C PRIVATE "THEIAMCR_C_EXPORTS")
endif()
target_link_libraries(TheiaMCR_C PRIVATE spdlog theiamcr_hardening)

# ==============================================================================
# Install rules (required for standard cmake --install)
# ==============================================================================
include(GNUInstallDirs)

install(TARGETS TheiaMCR_C
    EXPORT TheiaMCR_CTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

# Installs all files in include/ (including spdlog headers)
install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT TheiaMCR_CTargets
    FILE TheiaMCR_CTargets.cmake
    NAMESPACE TheiaMCR_C::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TheiaMCR_C
)

include(CMakePackageConfigHelpers)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/TheiaMCR_CConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/TheiaMCR_CConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TheiaMCR_C
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/TheiaMCR_CConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/TheiaMCR_CConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/TheiaMCR_CConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TheiaMCR_C
)

# ==============================================================================
# pybind11 Integration (optional)
# ==============================================================================
option(ENABLE_PYTHON_BINDINGS "Build pybind11 Python bindings" OFF)

if(ENABLE_PYTHON_BINDINGS)
    find_package(Python3 COMPONENTS Interpreter Development REQUIRED)
    
    # Try to find pybind11, if not found, fetch it automatically.
    # The download is pinned to the commit of the v3.1.0 release tag (a tag can be moved, a commit can't).
    find_package(pybind11 CONFIG QUIET)
    if(NOT pybind11_FOUND)
        message(STATUS "pybind11 not found, fetching v3.1.0 from GitHub...")
        include(FetchContent)
        FetchContent_Declare(
            pybind11
            GIT_REPOSITORY https://github.com/pybind/pybind11.git
            GIT_TAG        97bf890db679505a14dfe547a5e77bb2bd05dc90   # v3.1.0
        )
        FetchContent_MakeAvailable(pybind11)
    endif()

    pybind11_add_module(TheiaMCR_py
        src/TheiaMCR_pybind11.cpp
        src/TheiaMCR.cpp
        src/SimpleSerial.cpp
    )

    target_include_directories(TheiaMCR_py PRIVATE include)

    target_link_libraries(TheiaMCR_py PRIVATE spdlog theiamcr_hardening)

    install(TARGETS TheiaMCR_py
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

# ==============================================================================
# C++ Examples (optional)
# ==============================================================================
option(BUILD_EXAMPLES "Build C++ example executables" OFF)
if(BUILD_EXAMPLES)
    add_executable(Example_3.5
        Examples/cpp/Example_3.5.cpp
        src/SimpleSerial.cpp
        src/TheiaMCR.cpp
    )
    target_include_directories(Example_3.5 PRIVATE include)
    target_link_libraries(Example_3.5 PRIVATE spdlog theiamcr_hardening)
endif()

# ==============================================================================
# Unit tests with a mock MCR board (optional)
#   cmake --preset tests && cmake --build build-tests --config Debug
#   ctest --preset tests              (or: python tests/run_all_tests.py for the CRA test report)
# ==============================================================================
option(BUILD_TESTS "Build unit tests (mock MCR board, no hardware needed)" OFF)
if(BUILD_TESTS)
    enable_testing()
    add_executable(TheiaMCR_tests
        tests/cpp/test_main.cpp
        tests/cpp/test_input_validation.cpp
        tests/cpp/test_error_handling.cpp
        tests/cpp/test_fuzz_sendCmd.cpp
        tests/cpp/test_fuzz_target.cpp
        tests/cpp/test_no_unintended_motion.cpp
        tests/cpp/test_logging.cpp
        tests/cpp/test_robustness.cpp
        tests/cpp/test_c_api.cpp
        tests/cpp/test_serial_port.cpp
        src/SimpleSerial.cpp
        src/TheiaMCR.cpp
        src/TheiaMCR_C.cpp
    )
    target_include_directories(TheiaMCR_tests PRIVATE include tests/cpp)
    target_compile_definitions(TheiaMCR_tests PRIVATE THEIAMCR_C_EXPORTS)
    target_link_libraries(TheiaMCR_tests PRIVATE spdlog theiamcr_hardening)
    if(NOT WIN32)
        find_package(Threads REQUIRED)
        target_link_libraries(TheiaMCR_tests PRIVATE Threads::Threads)
    endif()
    if(MSVC AND THEIAMCR_SANITIZE)
        # the MSVC AddressSanitizer runtime DLL is next to cl.exe; copy it so the tests run without a VS prompt
        get_filename_component(MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
        add_custom_command(TARGET TheiaMCR_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${MSVC_BIN_DIR}/clang_rt.asan_dynamic-x86_64.dll" $<TARGET_FILE_DIR:TheiaMCR_tests>)
    endif()
    add_test(NAME TheiaMCR_tests COMMAND TheiaMCR_tests)

    # hardware check with a real MCR board (not run by ctest): TheiaMCR_hardware_check <port> [TL1250|TL410] [--unplug]
    add_executable(TheiaMCR_hardware_check
        tests/cpp/hardware_check.cpp
        src/SimpleSerial.cpp
        src/TheiaMCR.cpp
    )
    target_include_directories(TheiaMCR_hardware_check PRIVATE include)
    target_link_libraries(TheiaMCR_hardware_check PRIVATE spdlog theiamcr_hardening)

    # compile the code examples in docs/ (compile only, not run) so they can't drift from the API (needs Python 3)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        file(GLOB_RECURSE DOC_PAGES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/docs/*.md)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            ${DOC_PAGES} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_doc_snippets.py)
        execute_process(
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_doc_snippets.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/docs ${CMAKE_CURRENT_BINARY_DIR}/doc_snippets
            RESULT_VARIABLE DOC_SNIPPETS_RESULT)
        if(NOT DOC_SNIPPETS_RESULT EQUAL 0)
            message(FATAL_ERROR "docs/: a Python example has a syntax error (see above)")
        endif()
        enable_language(C)
        file(GLOB DOC_SNIPPET_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/doc_snippets/snippet_*.cpp
                                      ${CMAKE_CURRENT_BINARY_DIR}/doc_snippets/snippet_*.c)
        add_library(doc_snippets OBJECT ${DOC_SNIPPET_SOURCES})
        target_include_directories(doc_snippets PRIVATE include)
        target_link_libraries(doc_snippets PRIVATE spdlog)
        if(MSVC)
            target_compile_options(doc_snippets PRIVATE /wd4189)   # unused local variables in short examples
        else()
            target_compile_options(doc_snippets PRIVATE -Wno-unused-variable)
        endif()
    else()
        message(STATUS "Python 3 not found: the docs/ code examples are not compiled")
    endif()
endif()

# ==============================================================================
# libFuzzer target for the board reply parsing (clang only, testing only)
#   CC=clang CXX=clang++ cmake -B build-fuzz -DBUILD_FUZZERS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
#   cmake --build build-fuzz && build-fuzz/fuzz_mcr_replies -max_total_time=300 -max_len=600
# ==============================================================================
option(BUILD_FUZZERS "Build the libFuzzer target (clang only)" OFF)
if(BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "BUILD_FUZZERS needs clang (libFuzzer)")
    endif()
    add_executable(fuzz_mcr_replies
        tests/fuzz/fuzz_mcr_replies.cpp
        src/SimpleSerial.cpp
        src/TheiaMCR.cpp
    )
    target_include_directories(fuzz_mcr_replies PRIVATE include tests/cpp)
    target_compile_options(fuzz_mcr_replies PRIVATE
        -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g)
    target_link_options(fuzz_mcr_replies PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_libraries(fuzz_mcr_replies PRIVATE spdlog)
endif()
