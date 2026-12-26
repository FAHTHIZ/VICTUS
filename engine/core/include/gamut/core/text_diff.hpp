// SPDX-License-Identifier: Apache-2.0
// Line diff of two texts in memory (ADR-1176), for comparing a save with one of its previous
// generations (Studio's File > Previous Versions) without git. Lines are compared exactly
// (a trailing "\r" is ignored, so CRLF and LF files compare equal line by line).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::text_diff {

enum class Kind : std::uint8_t { Context, Added, Removed, Hunk };

struct Line {
    Kind kind{Kind::Context};
    std::string text;       // the line without its ending; a Hunk line is "@@ -a,b +c,d @@"
    std::uint32_t old_line{0}, new_line{0}; // 1-based; 0 where the side has no line (Hunk: none)
};

struct Diff {
    std::vector<Line> lines; // hunks with `context` unchanged lines around each change
    int added{0}, removed{0};
    bool truncated{false};   // more than `max_lines` output lines; counts still cover everything
    bool approximate{false}; // too large to align exactly: the changed middle is shown as replaced
};

struct Options {
    std::size_t context{3};
    std::size_t max_lines{2000};
    // Above this many cells (changed old lines x changed new lines, after the common start and
    // end are trimmed) the middle is not aligned and is reported as removed then added.
    std::size_t max_cells{16u * 1024u * 1024u};
};

// Changes that turn `before` into `after`. Equal texts give an empty diff.
[[nodiscard]] Diff diff_lines(std::string_view before, std::string_view after, const Options& options = {});

} // namespace gamut::text_diff
