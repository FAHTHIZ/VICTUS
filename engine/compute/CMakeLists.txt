# SPDX-License-Identifier: Apache-2.0
# Remote and local compute jobs (ADR-0508). Headless: no graphics dependency.
victus_add_module(compute
    SOURCES src/job.cpp src/store.cpp src/scheduler.cpp src/local.cpp src/kaggle.cpp src/image_qa.cpp src/curl.cpp src/cli.cpp
    DEPS VICTUS::Core
    PRIVATE_DEPS victus_monocypher)

# The Python worker is embedded as bytes (MSVC limits string literals to 64 KB).
set(_worker ${PROJECT_SOURCE_DIR}/tools/compute/worker/victus_worker.py)
set(_embed ${CMAKE_CURRENT_BINARY_DIR}/generated/victus_worker_embed.hpp)
# Also written at configure time: the clang-tidy CI job analyses a configured tree without
# building it, so every header the sources include must exist after configure.
if(NOT EXISTS ${_embed})
    execute_process(COMMAND ${CMAKE_COMMAND} -DINPUT=${_worker} -DOUTPUT=${_embed} -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_worker.cmake
        RESULT_VARIABLE _embed_result)
    if(NOT _embed_result EQUAL 0)
        message(FATAL_ERROR "Embedding the VICTUS compute worker failed (${_embed_result})")
    endif()
endif()
add_custom_command(
    OUTPUT ${_embed}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${_worker} -DOUTPUT=${_embed} -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_worker.cmake
    DEPENDS ${_worker} ${CMAKE_CURRENT_SOURCE_DIR}/embed_worker.cmake
    COMMENT "Embedding the VICTUS compute worker")
add_custom_target(victus_compute_worker_embed DEPENDS ${_embed})
add_dependencies(victus_compute victus_compute_worker_embed)
target_include_directories(victus_compute PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated ${PROJECT_SOURCE_DIR}/third_party/stb)
