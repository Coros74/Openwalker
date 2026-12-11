#pragma once

#include <cstdint>

namespace pwx {

class RandomSource {
public:
    virtual ~RandomSource() = default;
    virtual std::uint32_t next() noexcept = 0;
};

// Original walker uses a 32-bit linear congruential generator.
// Unsigned arithmetic supplies the required modulo 2^32 overflow.
class WalkerRandom final : public RandomSource {
public:
    explicit WalkerRandom(std::uint32_t seed = 1) noexcept : state_(seed) {}
    std::uint32_t next() noexcept override {
        state_ = state_ * UINT32_C(1664525) + UINT32_C(1013904223);
        return state_;
    }
    void seed(std::uint32_t seed) noexcept { state_ = seed; }
    std::uint32_t state() const noexcept { return state_; }

private:
    std::uint32_t state_;
};

} // namespace pwx
