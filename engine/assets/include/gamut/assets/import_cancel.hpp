// SPDX-License-Identifier: Apache-2.0
// Cooperative cancellation for imports already running (ADR-1143). A caller that may want to stop
// an import installs an ImportCancelScope on the importing thread; the importers check the flag
// between pieces of work (texture block rows and mip levels, mesh primitives, materials, FBX
// meshes) and return ErrorCode::Cancelled. AssetDatabase::import checks it once more before it
// writes, so a cancelled import never replaces the previous cooked file.
#pragma once

#include "gamut/core/result.hpp"

#include <atomic>

namespace gamut::assets {

// Sets the thread's cancel flag for its lifetime (nullptr: not cancellable) and restores the
// previous one afterwards, so scopes nest.
class ImportCancelScope {
public:
    explicit ImportCancelScope(const std::atomic<bool>* flag) noexcept;
    ~ImportCancelScope();
    ImportCancelScope(const ImportCancelScope&) = delete;
    ImportCancelScope& operator=(const ImportCancelScope&) = delete;

private:
    const std::atomic<bool>* previous_;
};

// The flag installed on this thread (nullptr when none). Code that hands work to other threads
// reads it here and passes the pointer along.
[[nodiscard]] const std::atomic<bool>* import_cancel_flag() noexcept;
[[nodiscard]] inline bool import_cancel_requested(const std::atomic<bool>* flag) noexcept {
    return flag && flag->load(std::memory_order_relaxed);
}
[[nodiscard]] inline bool import_cancel_requested() noexcept { return import_cancel_requested(import_cancel_flag()); }
// The error importers return when they stop early.
[[nodiscard]] Error import_cancelled_error();

} // namespace gamut::assets
