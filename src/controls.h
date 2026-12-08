// Button presses and what is selected. Host-testable.
#pragma once
#include "signals.h"

enum class Press : uint8_t { None, Short, Long };

// Short fires on release, Long fires once while still held.
class Button {
public:
    static constexpr uint32_t DEBOUNCE_MS = 20, LONG_MS = 600;
    Press update(bool down, uint32_t nowMs);
    bool held() const { return down_; }  // debounced

private:
    bool raw_ = false, down_ = false, longFired_ = false;
    uint32_t rawSince_ = 0, downSince_ = 0;
};

// What the two buttons together ask for.
enum class Action : uint8_t {
    None, NextMode, PreviousMode, ToggleOutputs, NextSpeed, NextVariant,
    PreviousModeUndoVariant,  // this hold of B had already changed the variant
};

// Pressing A while B is held steps back a mode, at once. Neither press then does
// anything else.
class Buttons {
public:
    Action update(bool aDown, bool bDown, uint32_t nowMs);

private:
    Button a_, b_;
    bool aUsed_ = false, bUsed_ = false, bChanged_ = false;
};

// Current mode, per-mode speed and variant, outputs on/off.
class Panel {
public:
    Panel();
    sig::Selection selection() const;
    bool outputsOn() const { return on_; }
    void nextMode();
    void previousMode();
    bool nextSpeed();    // false if nothing changed
    bool nextVariant();  // false if nothing changed
    void previousVariant();
    void toggleOutputs() { on_ = !on_; }

private:
    sig::Mode mode_ = sig::SQUARE;
    bool on_ = true;
    uint8_t speed_[sig::MODE_COUNT], variant_[sig::MODE_COUNT];
};
