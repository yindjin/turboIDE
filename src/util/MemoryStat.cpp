#include "util/MemoryStat.h"

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#else
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#endif

namespace memstat {

size_t CurrentBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
        return pmc.PrivateUsage;
    return 0;
#elif defined(__APPLE__)
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
        return static_cast<size_t>(info.phys_footprint);
    return 0;
#else
    if (FILE* f = std::fopen("/proc/self/smaps_rollup", "r")) {
        char line[256];
        size_t kb = 0;
        while (std::fgets(line, sizeof line, f))
            if (std::strncmp(line, "Pss:", 4) == 0) { kb = std::strtoul(line + 4, nullptr, 10); break; }
        std::fclose(f);
        if (kb) return kb * 1024;
    }
    if (FILE* f = std::fopen("/proc/self/statm", "r")) {
        unsigned long size = 0, resident = 0;
        int n = std::fscanf(f, "%lu %lu", &size, &resident);
        std::fclose(f);
        if (n == 2) return resident * static_cast<size_t>(sysconf(_SC_PAGESIZE));
    }
    return 0;
#endif
}

}  // namespace memstat
