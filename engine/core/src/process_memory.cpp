// SPDX-License-Identifier: Apache-2.0
// Process memory from the operating system (ADR-1200), for the player's `stats` command and
// diagnostics. Independent of gamut_alloc_tracking, so it works in shipped games.
#include "gamut/core/memory.hpp"

#include <format>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/heap.h>
#elif defined(__linux__)
#include <cstdio>
#include <cstring>
#endif

namespace gamut::memory {

ProcessMemory process_memory() noexcept {
    ProcessMemory m;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        m.resident_bytes = pmc.WorkingSetSize;
        m.peak_resident_bytes = pmc.PeakWorkingSetSize;
    }
#elif defined(__APPLE__)
    // TASK_VM_INFO carries the resident size and its peak; getrusage's ru_maxrss is a fallback.
    task_vm_info_data_t vm{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&vm), &count) == KERN_SUCCESS) {
        m.resident_bytes = vm.resident_size;
        m.peak_resident_bytes = vm.resident_size_peak;
    }
    if (m.peak_resident_bytes == 0) {
        rusage ru{};
        if (getrusage(RUSAGE_SELF, &ru) == 0) m.peak_resident_bytes = static_cast<std::uint64_t>(ru.ru_maxrss); // bytes on macOS
    }
#elif defined(__EMSCRIPTEN__)
    m.resident_bytes = m.peak_resident_bytes = emscripten_get_heap_size();
#elif defined(__linux__)
    // VmRSS and VmHWM in /proc/self/status are in kB.
    if (std::FILE* f = std::fopen("/proc/self/status", "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            unsigned long long kb = 0;
            if (std::strncmp(line, "VmRSS:", 6) == 0 && std::sscanf(line + 6, "%llu", &kb) == 1) m.resident_bytes = kb * 1024ull;
            else if (std::strncmp(line, "VmHWM:", 6) == 0 && std::sscanf(line + 6, "%llu", &kb) == 1)
                m.peak_resident_bytes = kb * 1024ull;
        }
        std::fclose(f);
    }
#endif
    if (m.peak_resident_bytes < m.resident_bytes) m.peak_resident_bytes = m.resident_bytes;
    return m;
}

std::string format_megabytes(std::uint64_t bytes) {
    return std::format("{:.1f} MB", static_cast<double>(bytes) / 1e6);
}

} // namespace gamut::memory
