# SPDX-License-Identifier: Apache-2.0
# The web player (ADR-0902): gamut_web.js + gamut_web.wasm + index.html, built with Emscripten.
# `gamut export --target web` copies these next to game/game.vpak; the page downloads the pack and
# runs it on WebGL 2 through the OpenGL ES 3.0 back end.
add_executable(gamut_web main.cpp)
target_link_libraries(gamut_web PRIVATE GAMUT::Player GAMUT::Platform GAMUT::Core SDL3::SDL3)
gamut_configure_target(gamut_web)
set_target_properties(gamut_web PROPERTIES SUFFIX ".html" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/web")
set(GAMUT_WEB_INITIAL_MEMORY "268435456" CACHE STRING "Initial wasm memory of the web player, in bytes")
target_link_options(gamut_web PRIVATE
    "-sMAX_WEBGL_VERSION=2" "-sMIN_WEBGL_VERSION=2" "-sFULL_ES3=1" "-sGL_ENABLE_GET_PROC_ADDRESS=1"
    "-sALLOW_MEMORY_GROWTH=1" "-sINITIAL_MEMORY=${GAMUT_WEB_INITIAL_MEMORY}" "-sMAXIMUM_MEMORY=4GB"
    "-sSTACK_SIZE=4MB"
    # The player's frame loop yields with emscripten_sleep(0); only main and player::run unwind.
    "-sASYNCIFY=1" "-sASYNCIFY_STACK_SIZE=65536"
    "-sEXPORTED_RUNTIME_METHODS=['FS','addRunDependency','removeRunDependency','UTF8ToString']"
    "-sFORCE_FILESYSTEM=1" "-lidbfs.js" "-sEXIT_RUNTIME=0"
    "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/shell.html")
set_property(TARGET gamut_web APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shell.html")
