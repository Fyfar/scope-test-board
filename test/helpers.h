#pragma once
#include <unity.h>
#include <vector>
#include "../src/signals.h"

inline uint8_t sampleAt(const uint32_t *block, uint32_t i) {
    return (block[i / 10] >> (3 * (i % 10))) & 7;
}

// One output pin of a block as a vector of 0/1.
inline std::vector<int> pin(const uint32_t *block, uint32_t words, int out) {
    std::vector<int> v(words * 10);
    for (uint32_t i = 0; i < v.size(); i++) v[i] = (sampleAt(block, i) >> out) & 1;
    return v;
}

static uint32_t pool[sig::POOL_WORDS];

inline sig::Signal make(sig::Mode m, uint8_t speed, uint8_t variant) {
    sig::Signal s = {};
    TEST_ASSERT_TRUE_MESSAGE(sig::build({m, speed, variant}, pool, sig::POOL_WORDS, s),
                             "build failed");
    return s;
}

// The achieved rate (samplesPerBit samples each) is within 0.1 % of `hz`.
inline void checkRate(const sig::Signal &s, uint32_t samplesPerBit, uint32_t hz) {
    double actual = double(sig::SYS_HZ) / s.divider / samplesPerBit;
    TEST_ASSERT_TRUE_MESSAGE(actual > hz * 0.999 && actual < hz * 1.001, "bit rate");
}
