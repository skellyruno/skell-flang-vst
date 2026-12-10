#include "SkellFlangusAdapter.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#if defined(_MSC_VER)
#define TEST_NOINLINE __declspec(noinline)
#else
#define TEST_NOINLINE __attribute__((noinline))
#endif
namespace { bool forbidAllocation = false; }
TEST_NOINLINE void* operator new(std::size_t n)
{
    if (forbidAllocation) std::abort();
    if (auto* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
TEST_NOINLINE void* operator new[](std::size_t n) { return ::operator new(n); }
TEST_NOINLINE void operator delete(void* p) noexcept { std::free(p); }
TEST_NOINLINE void operator delete[](void* p) noexcept { std::free(p); }
TEST_NOINLINE void operator delete(void* p, std::size_t) noexcept { std::free(p); }
TEST_NOINLINE void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)
int main()
{
    using Adapter = skell::private_research::FlangusAdapter;
    using Clock = std::chrono::steady_clock;
    constexpr auto states = std::array<Adapter::State, 3>{
        skell::flangusfx::defaults, Adapter::State{1, 0, 0, 0, 0, 128, -128, 0},
        Adapter::State{9, 1024, 1024, 128, 128, -128, 0, -128}};
    std::array<float, 8192> inL{}, inR{}, expectedL{}, expectedR{}, actualL{}, actualR{};
    for (std::size_t i = 0; i < inL.size(); ++i)
    {
        inL[i] = float(.11 * std::sin(i * .053) + .031 * std::cos(i * .317));
        inR[i] = float(.17 * std::cos(i * .062) - .021 * std::sin(i * .253));
    }
    inR[7] = -0.0f;
    for (const int rate : {32000, 44100, 48000, 88200, 96000, 192000})
    {
        double oldMs = 0.0, fastMs = 0.0;
        for (const auto& s : states)
        {
            Adapter reference, fast;
            REQUIRE(reference.prepare(rate, s, true) && fast.prepare(rate, s, true));
            for (const int frames : {0, 1, 126, 127, 128, rate * 2 + 5, rate * 8})
            {
                forbidAllocation = true;
                auto t = Clock::now();
                reference.reset();
                std::array<float, 127> zeroL{}, zeroR{};
                for (int pos = 0; pos < frames;)
                {
                    const auto n = std::min(127, frames - pos);
                    zeroL.fill(0); zeroR.fill(0);
                    REQUIRE(reference.process(zeroL.data(), zeroR.data(), n));
                    pos += n;
                }
                const auto old = Clock::now() - t;
                t = Clock::now();
                fast.resetWithSilentPreroll(static_cast<std::uint32_t>(frames));
                const auto now = Clock::now() - t;
                if (s == states.front() && frames == rate * 8)
                {
                    oldMs = std::chrono::duration<double, std::milli>(old).count();
                    fastMs = std::chrono::duration<double, std::milli>(now).count();
                }
                expectedL = actualL = inL; expectedR = actualR = inR;
                // Alternate callback sizes and precede later resets with non-zero history.
                for (int pos = 0, i = 0; pos < int(inL.size()); ++i)
                {
                    constexpr int blocks[]{1, 64, 127, 512, 255};
                    const int n = std::min(blocks[i % 5], int(inL.size()) - pos);
                    REQUIRE(reference.process(expectedL.data() + pos, expectedR.data() + pos, n));
                    REQUIRE(fast.process(actualL.data() + pos, actualR.data() + pos, n));
                    pos += n;
                }
                forbidAllocation = false;
                REQUIRE(std::memcmp(expectedL.data(), actualL.data(), sizeof(expectedL)) == 0);
                REQUIRE(std::memcmp(expectedR.data(), actualR.data(), sizeof(expectedR)) == 0);
            }
        }
        std::printf("%d Hz, 21 cases exact; default 8-second reset %.6f -> %.6f ms\n", rate, oldMs, fastMs);
    }
    return 0;
}
