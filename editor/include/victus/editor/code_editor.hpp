// SPDX-License-Identifier: Apache-2.0
// Opening project files in the user's code editor (ADR-0504). Pure command building, so it is
// unit tested without starting programs; Editor::open_in_code_editor launches the result.
#pragma once

#include "victus/core/result.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace victus::editor {

// Where an error or a search result points.
struct SourceLocation {
    std::string file; // project-relative (assets/...) or absolute
    int line{0};      // 1-based; 0 = no line
    int column{0};    // 1-based; 0 = no column
};

// Finds "path/to/file.luau:12" or "file.luau:12:5" in a message (Luau errors, the Problems
// list, `victus check` output). Only paths with a known source extension count, so times
// such as "12:30" are not taken for locations. Returns the first match.
[[nodiscard]] bool parse_source_location(std::string_view text, SourceLocation& out);

// How a code-editor command is chosen:
// - `command` (Studio preference "code_editor") is a command line with placeholders
//   {project} {file} {line} {column}, for example `code -g {file}:{line}:{column}` or
//   `subl {file}:{line}`. Words are split on spaces; "double quotes" keep spaces.
// - Empty: the first of `code` (VS Code), `codium`, `zed`, `subl` found by `find` opens the
//   project folder and the file at the line (`code {project} -g {file}:{line}:{column}`).
// - Nothing found: an empty argv, and the caller opens the file with the system handler.
// `find(name)` returns true when a program is on PATH (injected for tests).
[[nodiscard]] Result<std::vector<std::string>> code_editor_argv(std::string_view command, const std::string& project_dir,
                                                                const std::string& file, int line, int column,
                                                                const std::function<bool(std::string_view)>& find);

// Splits a command line into words ("double quotes" group, \" inside quotes is a quote).
// InvalidArgument on an unterminated quote.
[[nodiscard]] Result<std::vector<std::string>> split_command_line(std::string_view command);

// The Luau behaviour written by Assets > New Script: a table named after the file with
// start/update callbacks and the common optional ones commented out.
[[nodiscard]] std::string script_template(std::string_view class_name);
// "my enemy-ai" -> "MyEnemyAi"; never empty ("Script" when no letters or digits remain) and
// never starting with a digit.
[[nodiscard]] std::string script_class_name(std::string_view file_stem);

} // namespace victus::editor
