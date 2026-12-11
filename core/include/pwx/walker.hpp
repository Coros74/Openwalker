#pragma once

#include "pwx/controller.hpp"
#include "pwx/framebuffer.hpp"
#include <array>
#include <cstdint>

namespace pwx {

constexpr int kPokemonWidth = 64;
constexpr int kPokemonHeight = 48;
constexpr int kRouteWidth = 32;
constexpr int kRouteHeight = 48;
constexpr std::uint32_t kStepsPerWatt = 20;

struct WalkerSprites {
    std::array<SpriteView, 2> pokemon;
    SpriteView route;
    bool valid() const noexcept;
};

struct WalkState {
    std::uint32_t steps = 0;
    std::uint32_t watts = 0;
    // Carried independently of the displayed counters.
    std::uint32_t stepRemainder = 0;
    void addSteps(std::uint32_t count) noexcept;
};

enum class Screen { Home, Menu, Pokemon, Route, Status };

// Presentation state, not a save parser or a communication implementation.
class WalkerGame {
public:
    explicit WalkerGame(WalkerSprites sprites, WalkState initial = {}) noexcept
        : sprites_(sprites), walk_(initial) {}

    void press(Button button) noexcept;
    void tick(std::uint32_t elapsedMs) noexcept;
    void addSteps(std::uint32_t count) noexcept { walk_.addSteps(count); }
    void draw(Framebuffer& out) const noexcept;

    Screen screen() const noexcept { return screen_; }
    int selection() const noexcept { return selected_; }
    int pokemonFrame() const noexcept { return static_cast<int>(phaseMs_ / 500); }
    const WalkState& walkState() const noexcept { return walk_; }

private:
    WalkerSprites sprites_;
    WalkState walk_;
    Screen screen_ = Screen::Home;
    int selected_ = 0;
    std::uint32_t phaseMs_ = 0;
};

// Original placeholder artwork, not copyrighted assets extracted from the game.
WalkerSprites demoSprites() noexcept;

} // namespace pwx
