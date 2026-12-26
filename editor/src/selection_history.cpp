// SPDX-License-Identifier: Apache-2.0
// Selection history (ADR-1253): Alt+Left / Alt+Right step back and forward through earlier
// selections, like a browser's Back / Forward or an IDE's navigate-back. Studio notes each
// selection change once per frame; walking the history does not add to it. Objects deleted since
// drop out of a recalled selection; an entry that becomes empty is skipped.
#include "gamut/editor/editor.hpp"

#include <algorithm>

namespace gamut::editor {

namespace {
constexpr std::size_t kMaxHistory = 64;
} // namespace

void Editor::note_selection_history() {
    prune_selection();
    if (selection_ == selection_seen_) return;
    if (!selection_seen_.empty()) {
        selection_back_.push_back(std::move(selection_seen_));
        if (selection_back_.size() > kMaxHistory) selection_back_.erase(selection_back_.begin());
    }
    selection_forward_.clear(); // a new selection ends the forward branch
    selection_seen_ = selection_;
}

bool Editor::selection_history_step(bool forward) {
    note_selection_history(); // a change made this frame becomes the entry we step away from
    auto& from = forward ? selection_forward_ : selection_back_;
    auto& to = forward ? selection_back_ : selection_forward_;
    scene::Scene& s = active_scene();
    while (!from.empty()) {
        std::vector<Uuid> next = std::move(from.back());
        from.pop_back();
        std::erase_if(next, [&](const Uuid& u) { return s.find(u).is_null(); });
        if (next.empty() || next == selection_) continue;
        if (!selection_.empty()) to.push_back(selection_);
        selection_ = std::move(next);
        selection_seen_ = selection_;
        return true;
    }
    return false;
}

bool Editor::can_step_selection_history(bool forward) const noexcept {
    return forward ? !selection_forward_.empty() : !selection_back_.empty();
}

} // namespace gamut::editor
