// SPDX-License-Identifier: Apache-2.0
// Continuous integration for game projects (ADR-0604): `gamut ci` writes a ready-made workflow
// that builds the gamut tool from a pinned engine commit, then imports, checks, simulates,
// runs the project's tests (ADR-0850) and exports the game headless on every push.
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace gamut::project {

enum class CiProvider : std::uint8_t { GitHub, GitLab };
[[nodiscard]] const char* to_string(CiProvider provider) noexcept;
[[nodiscard]] Result<CiProvider> parse_ci_provider(std::string_view text);

struct CiOptions {
    CiProvider provider{CiProvider::GitHub};
    std::string engine_repo{"https://github.com/FAHTHIZ/gamut.git"};
    std::string engine_ref{"main"}; // a commit, tag or branch; a commit makes builds repeatable
    std::string project_dir{"."};   // the project folder relative to the repository root
    std::string artifact{"game"};   // export folder and artifact name
    int simulate_frames{600};       // headless gameplay frames (0 skips the step)
    bool export_game{true};
};

// Characters allowed in the repository, ref, folder and artifact settings; anything else (quotes,
// spaces, `$`, newlines) is refused so the text cannot change the workflow's meaning.
[[nodiscard]] Result<void> validate_ci_options(const CiOptions& options);

// The workflow file's text.
[[nodiscard]] Result<std::string> ci_recipe_text(const CiOptions& options);

// Where the workflow lives, relative to the repository root.
[[nodiscard]] std::string_view ci_recipe_path(CiProvider provider) noexcept;

// A file-name-safe artifact name from a project name ("My Game!" -> "my-game").
[[nodiscard]] std::string ci_artifact_name(std::string_view project_name);

struct CiWrite {
    fs::Path file;            // the workflow written (or found)
    fs::Path repository;      // the folder it is relative to
    std::string project_dir;  // the project inside it
    bool written{false};      // false: a file was already there and `force` was not set
    bool in_git{false};       // the repository root came from git
};

// Writes the workflow for the project at `project_root`. The repository root is git's top level
// when the project is inside a work tree (and git is on PATH), else the project folder itself;
// `options.project_dir` is replaced by the project's path inside it. Existing files are kept
// unless `force`.
[[nodiscard]] Result<CiWrite> write_ci_recipe(const fs::Path& project_root, CiOptions options, bool force = false);

} // namespace gamut::project
