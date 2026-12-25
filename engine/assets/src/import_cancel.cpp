// SPDX-License-Identifier: Apache-2.0
#include "gamut/assets/import_cancel.hpp"

namespace gamut::assets {

namespace {
thread_local const std::atomic<bool>* t_cancel = nullptr;
} // namespace

ImportCancelScope::ImportCancelScope(const std::atomic<bool>* flag) noexcept : previous_(t_cancel) { t_cancel = flag; }

ImportCancelScope::~ImportCancelScope() { t_cancel = previous_; }

const std::atomic<bool>* import_cancel_flag() noexcept { return t_cancel; }

Error import_cancelled_error() { return make_error(ErrorCode::Cancelled, "import cancelled"); }

} // namespace gamut::assets
