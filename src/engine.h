// Replays sample blocks on OUT0..OUT2 with PIO and two DMA channels.
#pragma once
#include "signals.h"

namespace engine {

constexpr unsigned PIN_BASE = 6;  // OUT0..OUT2 = GP6..GP8

void begin();
void start(const sig::Signal &signal);
void stop();  // outputs low

// Live signals: a block that is safe to rebuild (or nullptr), then queue it.
uint32_t *freeBlock();
void commit();

}  // namespace engine
