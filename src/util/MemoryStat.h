#pragma once
#include <cstddef>

// RAM milik proses ini, dengan metrik yang sama seperti monitor sistem:
// Windows = private working set, macOS = phys_footprint, Linux = PSS (fallback RSS).
namespace memstat {
size_t CurrentBytes();
}
