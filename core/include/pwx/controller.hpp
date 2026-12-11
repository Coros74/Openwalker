#pragma once

#include <optional>

namespace pwx {

// Only the three original logical controls enter the walker game.
// A phone, desktop keyboard, joystick or 3DS may implement the same contract.
enum class Button { Left, Confirm, Right };

class Controller {
public:
    virtual ~Controller() = default;
    // Return the next press event, or std::nullopt if no event is pending.
    virtual std::optional<Button> poll() = 0;
    // Current center-button level, independent of edge events.
    virtual bool confirmHeld() const noexcept { return false; }
};

// Converts an analog horizontal axis to one press per excursion.
// Releasing toward neutral rearms it; holding the stick does not spam presses.
class HorizontalAxis {
public:
    std::optional<Button> update(int value, int threshold, int deadzone) noexcept {
        const int direction = value <= -threshold ? -1 : value >= threshold ? 1 : 0;
        if (direction != 0 && direction != held_) {
            held_ = direction;
            return direction < 0 ? Button::Left : Button::Right;
        }
        if (value > -deadzone && value < deadzone) held_ = 0;
        return std::nullopt;
    }

private:
    int held_ = 0;
};

} // namespace pwx
