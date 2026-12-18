# SPDX-License-Identifier: Apache-2.0
add_executable(victus_render_showcase render_showcase/main.cpp)
target_link_libraries(victus_render_showcase PRIVATE VICTUS::Render VICTUS::Platform)
victus_configure_target(victus_render_showcase)

# Sample games are plain projects (open them with victus_editor or run them with `victus run`).
# Each one is validated headless: `victus check`, then a scripted play-through.
if(VICTUS_BUILD_TESTS)
    # Dungeon Crawler: the autoplay scene's hero clears all three generated floors by itself.
    add_test(NAME victus_sample_dungeon_crawler
        COMMAND ${CMAKE_COMMAND}
            -DVICTUS=$<TARGET_FILE:victus_cli>
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/dungeon_crawler
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/sample_dungeon_crawler
            -DSCENE=scenes/autoplay.vscene
            -DFRAMES=36000
            -DSEED=1
            "-DEXPECT=Dungeon cleared!;Floor 3 / 3"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_sample_test.cmake)
    set_tests_properties(victus_sample_dungeon_crawler PROPERTIES LABELS samples TIMEOUT 300)

    # Robot Arena: the autoplay scene's fighter clears all five waves of navmesh-driven robots.
    add_test(NAME victus_sample_arena
        COMMAND ${CMAKE_COMMAND}
            -DVICTUS=$<TARGET_FILE:victus_cli>
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/arena
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/sample_arena
            -DSCENE=scenes/autoplay.vscene
            -DFRAMES=12000
            -DSEED=1
            "-DEXPECT=Arena cleared!;Wave 5 / 5    Robots 0"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_sample_test.cmake)
    set_tests_properties(victus_sample_arena PROPERTIES LABELS samples TIMEOUT 300)

    # Ruin Runner: the autoplay scene's hero runs and jumps through all three platformer levels.
    add_test(NAME victus_sample_platformer
        COMMAND ${CMAKE_COMMAND}
            -DVICTUS=$<TARGET_FILE:victus_cli>
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/platformer
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/sample_platformer
            -DSCENE=scenes/autoplay.vscene
            -DFRAMES=6000
            -DSEED=1
            "-DEXPECT=Ruins cleared!;Level 3 / 3    Coins [0-9]+    Lives 9[0-9]"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_sample_test.cmake)
    set_tests_properties(victus_sample_platformer PROPERTIES LABELS samples TIMEOUT 300)

    # Hello Vix: the autoplay scene fires the mascot's wave and celebrate triggers; the controller
    # must play each one-shot and return to Idle (14 s: two waves and two celebrations).
    add_test(NAME victus_sample_hello_vix
        COMMAND ${CMAKE_COMMAND}
            -DVICTUS=$<TARGET_FILE:victus_cli>
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/hello_vix
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/sample_hello_vix
            -DSCENE=scenes/autoplay.vscene
            -DFRAMES=840
            -DSEED=1
            "-DEXPECT=Waves 2    Celebrations 2"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_sample_test.cmake)
    set_tests_properties(victus_sample_hello_vix PROPERTIES LABELS samples TIMEOUT 120)
endif()
