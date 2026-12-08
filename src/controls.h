// Button presses and what is selected. Host-testable.
#pragma once
#include "signals.h"

enum class Press : uint8_t { None, Short, Long };

// Short fires on release, Long fires once while still held.
class Button {
public:
    static constexpr uint32_t DEBOUNCE_MS = 20, LONG_MS = 600;
    Press update(bool down, uint32_t nowMs);

private:
    bool raw_ = false, down_ = false, longFired_ = false;
    uint32_t rawSince_ = 0, downSince_ = 0;
};

// Current mode, per-mode speed and variant, outputs on/off.
class Panel {
public:
    Panel();
    sig::Selection selection() const;
    bool outputsOn() const { return on_; }
    void nextMode();
    bool nextSpeed();    // false if nothing changed
    bool nextVariant();  // false if nothing changed
    void toggleOutputs() { on_ = !on_; }

private:
    sig::Mode mode_ = sig::SQUARE;
    bool on_ = true;
    uint8_t speed_[sig::MODE_COUNT], variant_[sig::MODE_COUNT];
};
