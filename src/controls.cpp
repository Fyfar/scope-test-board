#include "controls.h"

using namespace sig;

Press Button::update(bool down, uint32_t now) {
    if (down != raw_) {
        raw_ = down;
        rawSince_ = now;
    }
    if (raw_ != down_ && now - rawSince_ >= DEBOUNCE_MS) {
        down_ = raw_;
        if (down_) {
            downSince_ = rawSince_;
            longFired_ = false;
        } else if (!longFired_) {
            return Press::Short;
        }
    }
    if (down_ && raw_ && !longFired_ && now - downSince_ >= LONG_MS) {
        longFired_ = true;
        return Press::Long;
    }
    return Press::None;
}

// Below this SQUARE cannot offer the 5 ns delayed copy (the pattern would not fit).
static bool allowed(Mode mode, uint8_t speed, uint8_t variant) {
    return !(mode == SQUARE && variant == 2 && info(mode).hz[speed] < 10000);
}

Panel::Panel() {
    for (int m = 0; m < MODE_COUNT; m++) {
        speed_[m] = info(Mode(m)).defaultSpeed;
        variant_[m] = info(Mode(m)).defaultVariant;
    }
}

Selection Panel::selection() const { return {mode_, speed_[mode_], variant_[mode_]}; }

void Panel::nextMode() { mode_ = Mode((mode_ + 1) % MODE_COUNT); }

bool Panel::nextSpeed() {
    const uint8_t count = info(mode_).speedCount;
    if (count < 2) return false;
    speed_[mode_] = (speed_[mode_] + 1) % count;
    if (!allowed(mode_, speed_[mode_], variant_[mode_])) variant_[mode_] = 0;
    return true;
}

bool Panel::nextVariant() {
    const uint8_t count = info(mode_).variantCount;
    const uint8_t before = variant_[mode_];
    do {
        variant_[mode_] = (variant_[mode_] + 1) % count;
    } while (!allowed(mode_, speed_[mode_], variant_[mode_]));
    return variant_[mode_] != before;
}
