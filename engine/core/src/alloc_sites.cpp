// SPDX-License-Identifier: Apache-2.0
// Sampled allocation call stacks (ADR-1186). The table is fixed-size static storage so recording
// never allocates (it runs inside operator new); a spin lock guards it because samples are rare.
#include "gamut/core/memory.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <cxxabi.h>
#include <dlfcn.h>
#if (defined(__GLIBC__) || defined(__APPLE__)) && !defined(__ANDROID__)
#include <execinfo.h>
#define GAMUT_SITES_EXECINFO 1
#else
#include <unwind.h>
#define GAMUT_SITES_UNWIND 1
#endif
#endif

#if defined(_MSC_VER)
#define GAMUT_NOINLINE __declspec(noinline)
#else
#define GAMUT_NOINLINE [[gnu::noinline]]
#endif

namespace gamut::memory {

namespace {

constexpr std::size_t kMaxFrames = 24;
constexpr std::size_t kSlots = 4096;

struct Slot {
    std::uint64_t hash{0}; // 0 = empty
    std::uint32_t count{0};
    void* frames[kMaxFrames]{};
    std::uint64_t bytes{0};
    std::uint64_t samples{0};
};

std::array<Slot, kSlots> g_slots;
std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
std::atomic<std::uint64_t> g_rate{0};
std::atomic<std::uint64_t> g_dropped{0};
thread_local std::uint64_t t_counted = 0;
thread_local bool t_inside = false;

struct Lock {
    Lock() noexcept {
        while (g_lock.test_and_set(std::memory_order_acquire)) {
        }
    }
    ~Lock() { g_lock.clear(std::memory_order_release); }
};

std::uint64_t hash_frames(void* const* frames, std::size_t n) noexcept {
    std::uint64_t h = 1469598103934665603ull;
    for (std::size_t i = 0; i < n; ++i) {
        h ^= static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(frames[i]));
        h *= 1099511628211ull;
    }
    return h ? h : 1;
}

#if defined(GAMUT_SITES_UNWIND)
struct UnwindState {
    void** frames;
    std::size_t max, n, skip;
};
_Unwind_Reason_Code unwind_step(_Unwind_Context* ctx, void* arg) {
    auto* s = static_cast<UnwindState*>(arg);
    const std::uintptr_t pc = _Unwind_GetIP(ctx);
    if (!pc) return _URC_END_OF_STACK;
    if (s->skip) {
        --s->skip;
        return _URC_NO_REASON;
    }
    if (s->n >= s->max) return _URC_END_OF_STACK;
    s->frames[s->n++] = reinterpret_cast<void*>(pc);
    return _URC_NO_REASON;
}
#endif

} // namespace

GAMUT_NOINLINE std::size_t capture_stack(void** frames, std::size_t max, std::size_t skip) noexcept {
    if (!frames || max == 0) return 0;
    ++skip; // this function
#if defined(_WIN32)
    return static_cast<std::size_t>(CaptureStackBackTrace(static_cast<DWORD>(skip), static_cast<DWORD>(std::min<std::size_t>(max, 62)), frames, nullptr));
#elif defined(GAMUT_SITES_EXECINFO)
    void* buf[kMaxFrames + 16];
    const int want = static_cast<int>(std::min(max + skip, std::size(buf)));
    const int got = backtrace(buf, want);
    if (got <= static_cast<int>(skip)) return 0;
    const std::size_t n = std::min(max, static_cast<std::size_t>(got) - skip);
    std::memcpy(frames, buf + skip, n * sizeof(void*));
    return n;
#elif defined(GAMUT_SITES_UNWIND)
    UnwindState s{frames, max, 0, skip};
    _Unwind_Backtrace(unwind_step, &s);
    return s.n;
#else
    (void)skip;
    return 0;
#endif
}

std::string describe_frame(void* pc) {
    const auto addr = reinterpret_cast<std::uintptr_t>(pc);
#if defined(_WIN32)
    HMODULE mod = nullptr;
    char name[MAX_PATH] = {0};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(pc), &mod) &&
        GetModuleFileNameA(mod, name, MAX_PATH)) {
        const char* base = std::strrchr(name, '\\');
        return std::format("{}+0x{:x}", base ? base + 1 : name, addr - reinterpret_cast<std::uintptr_t>(mod));
    }
#elif !defined(__EMSCRIPTEN__)
    Dl_info info{};
    if (dladdr(pc, &info)) {
        std::string module = info.dli_fname ? info.dli_fname : "?";
        if (const std::size_t slash = module.rfind('/'); slash != std::string::npos) module = module.substr(slash + 1);
        if (info.dli_sname) {
            int status = 0;
            char* demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
            std::string fn = status == 0 && demangled ? demangled : info.dli_sname;
            std::free(demangled);
            return std::format("{} +0x{:x} ({})", fn, addr - reinterpret_cast<std::uintptr_t>(info.dli_saddr), module);
        }
        return std::format("{}+0x{:x}", module, addr - reinterpret_cast<std::uintptr_t>(info.dli_fbase));
    }
#endif
    return std::format("0x{:x}", addr);
}

std::string allocation_site_name(const AllocationSite& site, std::size_t depth) {
    std::string out;
    std::size_t used = 0;
    std::string fallback;
    for (void* pc : site.frames) {
        std::string d = describe_frame(pc);
        if (fallback.empty()) fallback = d;
        const bool plumbing = d.starts_with("std::") || d.starts_with("operator new") || d.starts_with("__gnu_cxx::") ||
                              d.starts_with("gamut::memory::") || d.find("(libstdc++") != std::string::npos ||
                              d.find("(libc++") != std::string::npos;
        if (plumbing) continue;
        if (!out.empty()) out += " < ";
        out += d;
        if (++used >= depth) break;
    }
    return out.empty() ? (fallback.empty() ? std::string("(no stack)") : fallback) : out;
}

void set_allocation_sampling(std::uint64_t sample_bytes) noexcept { g_rate.store(sample_bytes, std::memory_order_relaxed); }
std::uint64_t allocation_sampling() noexcept { return g_rate.load(std::memory_order_relaxed); }
std::uint64_t dropped_allocation_samples() noexcept { return g_dropped.load(std::memory_order_relaxed); }

void reset_allocation_sites() noexcept {
    Lock lock;
    for (Slot& s : g_slots) s = Slot{};
    g_dropped.store(0, std::memory_order_relaxed);
}

std::vector<AllocationSite> allocation_sites(std::size_t max) {
    std::vector<AllocationSite> out;
    {
        // Copy under the lock, without allocating while holding it from inside operator new:
        // this thread is not inside an allocation here, and t_inside keeps its own vector
        // growth from sampling itself.
        t_inside = true;
        Lock lock;
        out.reserve(256);
        for (const Slot& s : g_slots) {
            if (!s.hash) continue;
            AllocationSite site;
            site.frames.assign(s.frames, s.frames + s.count);
            site.bytes = s.bytes;
            site.samples = s.samples;
            out.push_back(std::move(site));
        }
        t_inside = false;
    }
    std::sort(out.begin(), out.end(), [](const AllocationSite& a, const AllocationSite& b) {
        return a.bytes != b.bytes ? a.bytes > b.bytes : a.samples > b.samples;
    });
    if (out.size() > max) out.resize(max);
    return out;
}

namespace detail {

void record_allocation_sample(void* const* frames, std::size_t count, std::uint64_t bytes) noexcept {
    count = std::min(count, kMaxFrames);
    const std::uint64_t h = hash_frames(frames, count);
    Lock lock;
    for (std::size_t probe = 0; probe < 64; ++probe) {
        Slot& s = g_slots[(h + probe) % kSlots];
        if (s.hash == h && s.count == count && std::equal(frames, frames + count, s.frames)) {
            s.bytes += bytes;
            ++s.samples;
            return;
        }
        if (s.hash == 0) {
            s.hash = h;
            s.count = static_cast<std::uint32_t>(count);
            std::copy(frames, frames + count, s.frames);
            s.bytes = bytes;
            s.samples = 1;
            return;
        }
    }
    g_dropped.fetch_add(1, std::memory_order_relaxed);
}

GAMUT_NOINLINE void maybe_sample_allocation(std::size_t bytes) noexcept {
    const std::uint64_t rate = g_rate.load(std::memory_order_relaxed);
    if (rate == 0 || t_inside) return;
    t_counted += bytes;
    if (t_counted < rate) return;
    const std::uint64_t weight = t_counted;
    t_counted = 0;
    t_inside = true;
    void* frames[kMaxFrames];
    // Skip this function and the tracked operator new / tracked_alloc above it.
    const std::size_t n = capture_stack(frames, kMaxFrames, 2);
    if (n) record_allocation_sample(frames, n, weight);
    t_inside = false;
}

} // namespace detail

} // namespace gamut::memory
