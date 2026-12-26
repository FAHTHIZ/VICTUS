// SPDX-License-Identifier: Apache-2.0
#include "gamut/core/text_diff.hpp"

#include <algorithm>
#include <format>

namespace gamut::text_diff {
namespace {

std::vector<std::string_view> split(std::string_view s) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < s.size()) {
        const std::size_t nl = s.find('\n', i);
        std::string_view line = s.substr(i, nl == std::string_view::npos ? std::string_view::npos : nl - i);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.push_back(line);
        if (nl == std::string_view::npos) break;
        i = nl + 1;
    }
    return out;
}

struct Op {
    Kind kind;
    std::size_t a, b; // indices into the old and new lines (the one that applies)
};

} // namespace

Diff diff_lines(std::string_view before, std::string_view after, const Options& options) {
    const std::vector<std::string_view> a = split(before), b = split(after);
    std::size_t pre = 0;
    while (pre < a.size() && pre < b.size() && a[pre] == b[pre]) ++pre;
    std::size_t suf = 0;
    while (suf < a.size() - pre && suf < b.size() - pre && a[a.size() - 1 - suf] == b[b.size() - 1 - suf]) ++suf;
    const std::size_t n = a.size() - pre - suf, m = b.size() - pre - suf;

    Diff d;
    std::vector<Op> ops; // the whole edit script, in order
    ops.reserve(a.size() + m);
    for (std::size_t i = 0; i < pre; ++i) ops.push_back({Kind::Context, i, i});
    if (n > 0 && m > 0 && n * m <= options.max_cells) {
        // Longest common subsequence over the changed middle, one byte per cell for the path.
        std::vector<std::uint32_t> row(m + 1, 0), next(m + 1, 0);
        std::vector<std::uint8_t> dir(n * m); // 0 = match, 1 = drop old, 2 = drop new
        for (std::size_t i = n; i-- > 0;) {
            std::fill(next.begin(), next.end(), 0u);
            for (std::size_t j = m; j-- > 0;) {
                std::uint8_t& c = dir[i * m + j];
                if (a[pre + i] == b[pre + j]) {
                    next[j] = row[j + 1] + 1;
                    c = 0;
                } else if (row[j] >= next[j + 1]) {
                    next[j] = row[j];
                    c = 1;
                } else {
                    next[j] = next[j + 1];
                    c = 2;
                }
            }
            std::swap(row, next);
        }
        std::size_t i = 0, j = 0;
        while (i < n && j < m) {
            const std::uint8_t c = dir[i * m + j];
            if (c == 0) ops.push_back({Kind::Context, pre + i++, pre + j++});
            else if (c == 1) ops.push_back({Kind::Removed, pre + i++, pre + j});
            else ops.push_back({Kind::Added, pre + i, pre + j++});
        }
        for (; i < n; ++i) ops.push_back({Kind::Removed, pre + i, pre + m});
        for (; j < m; ++j) ops.push_back({Kind::Added, pre + n, pre + j});
    } else {
        d.approximate = n > 0 && m > 0;
        for (std::size_t i = 0; i < n; ++i) ops.push_back({Kind::Removed, pre + i, pre});
        for (std::size_t j = 0; j < m; ++j) ops.push_back({Kind::Added, pre + n, pre + j});
    }
    for (std::size_t k = 0; k < suf; ++k) ops.push_back({Kind::Context, a.size() - suf + k, b.size() - suf + k});

    // Hunks: changes with `context` lines around them; nearby changes share a hunk.
    const std::size_t ctx = options.context;
    std::size_t k = 0;
    while (k < ops.size()) {
        if (ops[k].kind == Kind::Context) {
            ++k;
            continue;
        }
        const std::size_t start = k >= ctx ? k - ctx : 0;
        std::size_t end = k; // one past the last op of the hunk
        for (std::size_t run = 0; end < ops.size(); ++end) {
            if (ops[end].kind == Kind::Context) {
                if (++run > 2 * ctx) break;
            } else {
                run = 0;
            }
        }
        // Trim the trailing context to `ctx`.
        std::size_t t = end;
        while (t > k && ops[t - 1].kind == Kind::Context) --t;
        if (end - t > ctx) end = t + ctx;
        std::size_t old_n = 0, new_n = 0;
        for (std::size_t q = start; q < end; ++q) {
            if (ops[q].kind != Kind::Added) ++old_n;
            if (ops[q].kind != Kind::Removed) ++new_n;
        }
        const std::size_t old_start = old_n ? ops[start].a + 1 : ops[start].a;
        const std::size_t new_start = new_n ? ops[start].b + 1 : ops[start].b;
        auto emit = [&](Line l) {
            if (d.lines.size() >= options.max_lines) d.truncated = true;
            else d.lines.push_back(std::move(l));
        };
        emit({Kind::Hunk, std::format("@@ -{},{} +{},{} @@", old_start, old_n, new_start, new_n), 0, 0});
        for (std::size_t q = start; q < end; ++q) {
            const Op& o = ops[q];
            if (o.kind == Kind::Added) {
                ++d.added;
                emit({Kind::Added, std::string(b[o.b]), 0, static_cast<std::uint32_t>(o.b + 1)});
            } else if (o.kind == Kind::Removed) {
                ++d.removed;
                emit({Kind::Removed, std::string(a[o.a]), static_cast<std::uint32_t>(o.a + 1), 0});
            } else {
                emit({Kind::Context, std::string(a[o.a]), static_cast<std::uint32_t>(o.a + 1), static_cast<std::uint32_t>(o.b + 1)});
            }
        }
        k = end;
    }
    return d;
}

} // namespace gamut::text_diff
