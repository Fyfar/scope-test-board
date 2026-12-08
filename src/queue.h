// Which block plays next. advance() runs in the DMA interrupt, freeBlock() and
// commit() in the main loop; no Arduino or SDK headers so it can be tested.
#pragma once
#include <stdint.h>

// By the time the completion interrupt runs, the control channel has already
// started the queued block, so advance() chooses the one after it.
struct BlockQueue {
    volatile uint8_t playing = 0, queued = 0;
    volatile int8_t ready = -1;  // live: built, waiting to be queued
    uint32_t everyN = 0, phase = 0;
    bool live = false;

    void start(uint32_t n, bool isLive) {
        everyN = n;
        live = isLive;
        phase = 0;
        playing = 0;
        queued = live ? 1 : 0;
        ready = live ? 2 : -1;
        if (everyN) queued = eventOrNormal();
    }

    __attribute__((always_inline)) uint8_t advance() {
        playing = queued;
        if (live) {
            if (ready >= 0) {
                queued = ready;
                ready = -1;
            } else {
                queued = playing;  // main loop is late: repeat
            }
        } else if (everyN) {
            queued = eventOrNormal();
        }
        return queued;
    }

    int freeBlock() const {
        if (ready >= 0) return -1;
        for (int i = 0; i < 3; i++)
            if (i != playing && i != queued) return i;
        return -1;
    }

    void commit(int i) {
        __asm__ volatile("" ::: "memory");  // block contents written first
        ready = i;
    }

private:
    // Block number k (from 0) is the event block when k % everyN == everyN - 1.
    // A counter, because division is not available from RAM.
    __attribute__((always_inline)) uint8_t eventOrNormal() {
        if (++phase == everyN) phase = 0;
        return phase == everyN - 1;
    }
};
