// SPDX-License-Identifier: Apache-2.0
// macOS application bundles for exported games (ADR-0437):
//
//   <output>/<Name>.app/Contents/Info.plist
//   <output>/<Name>.app/Contents/MacOS/<Name>               the player
//   <output>/<Name>.app/Contents/Resources/game/game.vpak
//   <output>/<Name>.app/Contents/Resources/<Name>.icns      from window.icon (or the VICTUS icon)
//   <output>/<Name>.app/Contents/Resources/export.json, THIRD_PARTY_NOTICES.txt, CREDITS.md
//
// The player finds its game in Contents/Resources/game when it runs from Contents/MacOS.
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/result.hpp"
#include "victus/render/image.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::player {

// Apple icon image: PNG members at 16, 32, 64, 128, 256 and 512 px resized from `source`.
[[nodiscard]] Result<std::vector<std::uint8_t>> make_icns(const render::Image& source);

// Reverse-DNS bundle identifier for a game name ("My Game!" -> "io.victus.game.my-game").
[[nodiscard]] std::string bundle_identifier(std::string_view game_name);

// Info.plist of a game bundle (XML-escaped values).
[[nodiscard]] std::string macos_info_plist(std::string_view display_name, std::string_view executable,
                                           std::string_view identifier, std::string_view icon_file,
                                           std::string_view version);

// The game folder an exported player runs by default: <exe dir>/game, or for a player inside a
// bundle's Contents/MacOS, Contents/Resources/game.
[[nodiscard]] fs::Path default_game_folder(const fs::Path& executable_dir);

} // namespace victus::player
