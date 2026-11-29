// SPDX-License-Identifier: AGPL-3.0-only
// Recovered from user-supplied skelly-SHARE-main extract, section 3a.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace skelly::flangerfx
{
constexpr int params = 12;
using State = std::array<int, params>; // raw controls, all from 0
constexpr State defaults { 0, 2000, 2000, 118, 0, 0, 23, 0, 1024, 3500, 3000, 2500 };
constexpr State rawMax { 1024, 5000, 5000, 360, 5000, 1024, 100, 1024, 1024, 5000, 5000, 5000 };

// FL's saved state: i32 version (1), then twelve i32 in control order (later versions are not skellyd by FL either)
std::optional<State> parse (const std::vector<std::uint8_t>& state);
void toParams (const State& s, float* params) noexcept;
State fromParams (const float* params) noexcept;
const char* paramName (int param) noexcept;
std::string paramText (int param, float value01);

class Engine
{
public:
    Engine();
    ~Engine();
    void prepare (int sampleRate); // allocates the delay lines and applies the rate
    void setParam (int index, int raw) noexcept;
    void load (const State& s) noexcept;
    void enable() noexcept; // FL's "enabled" notification: delay lines cleared, LFO restarted, feedback at 0
    int param (int index) const noexcept;
    void render (const float* in, float* out, int n) noexcept; // interleaved stereo; in may equal out

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace skelly::flangerfx
