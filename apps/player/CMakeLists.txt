# SPDX-License-Identifier: Apache-2.0
# The library target is gamut_player (engine/player); the executable keeps that file name.
add_executable(gamut_player_app main.cpp)
set_target_properties(gamut_player_app PROPERTIES OUTPUT_NAME gamut_player)
target_link_libraries(gamut_player_app PRIVATE GAMUT::Player)
gamut_configure_target(gamut_player_app)
gamut_windows_gui_app(gamut_player_app "Gamut game")
