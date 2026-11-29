#pragma once
#include <cstdint>
namespace heapProbe {
struct Counts { std::uint64_t allocations, frees; };
void start() noexcept;
Counts stop() noexcept;
// Positive control checks all wrapped C APIs and over-aligned C++ new/delete.
bool selfTest() noexcept;
}
