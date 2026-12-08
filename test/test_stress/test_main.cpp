#include <vector>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "../helpers.h"

using namespace sig;

void setUp() {}
void tearDown() {}

// Rare-event signals: one event block in every `blocks`. When that is 1 the
// event block itself is looped.
struct Pair {
    const uint32_t *normal, *event;
    uint32_t words;
};

static Pair rare(const Signal &s, uint32_t blocks) {
    TEST_ASSERT_FALSE(s.live);
    if (blocks == 1) {
        TEST_ASSERT_EQUAL_UINT32(0, s.everyN);
        return {nullptr, s.block[0], s.words};
    }
    TEST_ASSERT_EQUAL_UINT32(blocks, s.everyN);
    return {s.block[0], s.block[1], s.words};
}

static void checkGlitchOrDropout(Mode mode) {
    const uint32_t rate[] = {100, 10000, 1000000};
    for (uint8_t sp = 0; sp < 3; sp++) {
        for (uint8_t v = 0; v < 3; v++) {
            const uint32_t hz = info(mode).hz[sp], p = SYS_HZ / hz, periods = sp == 0 ? 10 : 100;
            Signal s = make(mode, sp, v);
            TEST_ASSERT_EQUAL_UINT32(1, s.divider);
            Pair b = rare(s, rate[v] / periods);
            TEST_ASSERT_EQUAL_UINT32(p * periods, b.words * 10);

            auto out = pin(b.event, b.words, 0), ref = pin(b.event, b.words, 1),
                 mark = pin(b.event, b.words, 2);
            const uint32_t hit = periods / 2 * p;  // start of the affected period
            for (uint32_t i = 0; i < out.size(); i++) {
                const bool inHit = i >= hit && i < hit + p;
                int expected = ref[i];
                const uint32_t spike = hit + p * 3 / 4 - 2;  // 4 samples = 20 ns
                if (mode == GLITCH && i >= spike && i < spike + 4) expected = 1;
                if (mode == DROPOUT && inHit) expected = 0;
                TEST_ASSERT_EQUAL_INT(i % p < p / 2, ref[i]);
                TEST_ASSERT_EQUAL_INT(expected, out[i]);
                TEST_ASSERT_EQUAL_INT(inHit, mark[i]);
            }
            if (b.normal) {
                auto o = pin(b.normal, b.words, 0), r = pin(b.normal, b.words, 1);
                for (uint32_t i = 0; i < o.size(); i++) {
                    TEST_ASSERT_EQUAL_INT(i % p < p / 2, o[i]);
                    TEST_ASSERT_EQUAL_INT(o[i], r[i]);
                    TEST_ASSERT_EQUAL_INT(0, sampleAt(b.normal, i) >> 2);
                }
            }
        }
    }
}

static void test_glitch() { checkGlitchOrDropout(GLITCH); }
static void test_dropout() { checkGlitchOrDropout(DROPOUT); }

static void test_burst_ten_pulses_at_each_repetition_period() {
    const uint32_t blocks[] = {2, 10, 100};  // 200 us, 1 ms, 10 ms in 100 us blocks
    for (uint8_t sp = 0; sp < 3; sp++) {
        for (uint8_t v = 0; v < 3; v++) {
            const uint32_t p = SYS_HZ / info(BURST).hz[sp];
            Signal s = make(BURST, sp, v);
            TEST_ASSERT_EQUAL_UINT32(1, s.divider);
            Pair b = rare(s, blocks[v]);
            TEST_ASSERT_EQUAL_UINT32(20000, b.words * 10);
            for (uint32_t i = 0; i < 20000; i++) {
                const bool ref = i % p < p / 2;
                TEST_ASSERT_EQUAL_UINT8((i < 10 * p && ref) | ref << 1 | (i < p) << 2,
                                        sampleAt(b.event, i));
                TEST_ASSERT_EQUAL_UINT8(ref << 1, sampleAt(b.normal, i));
            }
        }
    }
}

// -------------------------------------------------------------------- JITTER

static void test_jitter_offset_stays_in_range_and_goes_both_ways() {
    for (int max : {1, 4}) {
        int low = 0, high = 0;
        uint32_t r = 1;
        for (int i = 0; i < 1000; i++) {
            r ^= r << 13, r ^= r >> 17, r ^= r << 5;
            int o = jitterOffset(r, max);
            TEST_ASSERT_TRUE(o >= -max && o <= max);
            low = o < low ? o : low;
            high = o > high ? o : high;
        }
        TEST_ASSERT_EQUAL_INT(-max, low);
        TEST_ASSERT_EQUAL_INT(max, high);
    }
}

static std::vector<int> edges(const std::vector<int> &v) {
    std::vector<int> at;
    for (size_t i = 1; i < v.size(); i++)
        if (v[i] != v[i - 1]) at.push_back(i);
    return at;
}

static void test_jitter_edges_move_within_the_limit() {
    for (uint8_t sp = 0; sp < 3; sp++) {
        for (uint8_t v = 0; v < 2; v++) {
            const uint32_t p = SYS_HZ / info(JITTER).hz[sp], periods = sp == 0 ? 100 : 1000;
            const int max = v == 0 ? 1 : 4;  // 5 ns or 20 ns
            Signal s = make(JITTER, sp, v);
            TEST_ASSERT_EQUAL_UINT32(1, s.divider);
            TEST_ASSERT_EQUAL_UINT32(0, s.everyN);
            TEST_ASSERT_EQUAL_UINT32(0, (s.words * 10) % (p * periods));
            auto out = edges(pin(s.block[0], s.words, 0)), ref = edges(pin(s.block[0], s.words, 1));
            TEST_ASSERT_EQUAL_UINT32(ref.size(), out.size());
            int moved = 0;
            for (size_t i = 0; i < ref.size(); i++) {
                TEST_ASSERT_TRUE(abs(out[i] - ref[i]) <= max);
                moved += out[i] != ref[i];
            }
            TEST_ASSERT_TRUE_MESSAGE(moved > int(ref.size() / 4), "edges actually jitter");
            auto mark = pin(s.block[0], s.words, 2);
            for (uint32_t i = 0; i < p * periods; i++) TEST_ASSERT_EQUAL_INT(i < p, mark[i]);
        }
    }
}

// ---------------------------------------------------------------------- PRBS

static void test_prbs_is_maximal_length_with_clock_and_marker() {
    const int order[] = {7, 9, 15}, tap[] = {6, 5, 14};
    for (uint8_t sp = 0; sp < 3; sp++) {
        for (uint8_t v = 0; v < 3; v++) {
            Signal s = make(PRBS, sp, v);
            checkRate(s, 2, info(PRBS).hz[sp]);
            const int n = order[v], length = (1 << n) - 1;
            auto data = pin(s.block[0], s.words, 0), clk = pin(s.block[0], s.words, 1),
                 mark = pin(s.block[0], s.words, 2);
            const int total = data.size() / 2;
            TEST_ASSERT_EQUAL_INT(0, total % length);
            std::vector<int> bit(total);
            for (int k = 0; k < total; k++) {
                bit[k] = data[2 * k];
                TEST_ASSERT_EQUAL_INT(bit[k], data[2 * k + 1]);
                TEST_ASSERT_EQUAL_INT(0, clk[2 * k]);
                TEST_ASSERT_EQUAL_INT(1, clk[2 * k + 1]);
                TEST_ASSERT_EQUAL_INT(k % length == 0, mark[2 * k]);
            }
            for (int k = 0; k < total; k++)  // recurrence, including across the wrap
                TEST_ASSERT_EQUAL_INT(
                    bit[(k + total - tap[v]) % total] ^ bit[(k + total - n) % total], bit[k]);
            int ones = 0;
            for (int k = 0; k < length; k++) ones += bit[k];
            TEST_ASSERT_EQUAL_INT(1 << (n - 1), ones);
        }
    }
}

// ------------------------------------------------------------------ UART-ERR

// Digits decoded from one pin; `bad` collects the frame numbers with a low stop.
static std::string frames(const uint32_t *block, uint32_t words, int out, std::vector<int> &bad) {
    auto tx = pin(block, words, out);
    std::string text;
    for (int f = 0; f < 10; f++) {
        const int at = f * 12;
        TEST_ASSERT_EQUAL_INT(1, tx[at]);
        TEST_ASSERT_EQUAL_INT(1, tx[at + 1]);  // idle
        TEST_ASSERT_EQUAL_INT(0, tx[at + 2]);  // start
        int byte = 0;
        for (int b = 0; b < 8; b++) byte |= tx[at + 3 + b] << b;
        if (!tx[at + 11]) bad.push_back(f);
        text += char(byte);
    }
    return text;
}

static void test_uart_err_one_bad_stop_bit_in_n_frames() {
    const uint32_t blocks[] = {1, 10, 100};
    for (uint8_t sp = 0; sp < 3; sp++) {
        for (uint8_t v = 0; v < 3; v++) {
            Signal s = make(UART_ERR, sp, v);
            checkRate(s, 1, info(UART_ERR).hz[sp]);
            Pair b = rare(s, blocks[v]);
            TEST_ASSERT_EQUAL_UINT32(120, b.words * 10);
            std::vector<int> bad, ref;
            TEST_ASSERT_EQUAL_STRING("0123456789", frames(b.event, b.words, 0, bad).c_str());
            TEST_ASSERT_EQUAL_STRING("0123456789", frames(b.event, b.words, 1, ref).c_str());
            TEST_ASSERT_EQUAL_UINT32(1, bad.size());
            TEST_ASSERT_EQUAL_UINT32(0, ref.size());
            auto mark = pin(b.event, b.words, 2);
            for (int i = 0; i < 120; i++)
                TEST_ASSERT_EQUAL_INT(i >= bad[0] * 12 + 2 && i < bad[0] * 12 + 12, mark[i]);
            if (b.normal) {
                std::vector<int> none;
                frames(b.normal, b.words, 0, none);
                TEST_ASSERT_EQUAL_UINT32(0, none.size());
                for (int bit : pin(b.normal, b.words, 2)) TEST_ASSERT_EQUAL_INT(0, bit);
            }
        }
    }
}

// -------------------------------------------------------------- trigger hint

// The width on the display must separate the fault from every normal pulse.
static void test_trigger_hint_threshold_catches_only_the_fault() {
    for (Mode m : {GLITCH, DROPOUT, BURST}) {
        for (uint8_t sp = 0; sp < info(m).speedCount; sp++) {
            for (uint8_t v = 0; v < info(m).variantCount; v++) {
                const char *hint = triggerHint({m, sp, v});
                TEST_ASSERT_NOT_NULL(hint);
                TEST_ASSERT_TRUE_MESSAGE(strlen(hint) <= 21, "one display row");
                char sign = 0, unit[3] = {};
                unsigned value = 0;
                TEST_ASSERT_EQUAL_INT(3, sscanf(hint, "TRIG %cpulse %*c%u%2s", &sign, &value, unit));
                const size_t limit = unit[0] == 'u' ? value * 200 : value / 5;  // samples
                const bool positive = sign == '+';

                const Signal s = make(m, sp, v);
                const uint32_t *normal = s.block[0], *event = s.everyN ? s.block[1] : s.block[0];
                std::vector<int> wave;
                for (const uint32_t *block : {normal, event, normal, event, normal}) {
                    const auto out = pin(block, s.words, 0);
                    wave.insert(wave.end(), out.begin(), out.end());
                }

                int matches = 0;
                size_t start = 0;
                for (size_t i = 1; i < wave.size(); i++) {
                    if (wave[i] == wave[i - 1]) continue;
                    const size_t length = i - start;
                    if (start && wave[start] == positive &&
                        (positive ? length < limit : length > limit))
                        matches++;
                    start = i;
                }
                // Two events in the capture (five if every block has one). A burst
                // is found by the gap before it, and only one gap is complete.
                TEST_ASSERT_EQUAL_INT_MESSAGE(!s.everyN ? 5 : m == BURST ? 1 : 2, matches, hint);
            }
        }
    }
}

static void test_trigger_hint_only_for_rare_events() {
    TEST_ASSERT_EQUAL_STRING("TRIG OUT2 rising", triggerHint({UART_ERR, 0, 0}));
    for (Mode m : {SQUARE, PWM, UART, SPI, I2C, WS2812, MANCHESTER, CAN, JITTER, PRBS})
        TEST_ASSERT_NULL(triggerHint({m, 0, 0}));
}

// --------------------------------------------------------------- everything

static void test_every_combination_fits_the_pool() {
    for (int m = 0; m < MODE_COUNT; m++) {
        const ModeInfo &mode = info(Mode(m));
        for (uint8_t sp = 0; sp < mode.speedCount; sp++) {
            for (uint8_t v = 0; v < mode.variantCount; v++) {
                if (m == SQUARE && v == 2 && mode.hz[sp] < 10000) continue;  // not offered
                Signal s = make(Mode(m), sp, v);
                const uint32_t blocks = s.live ? 3 : s.everyN ? 2 : 1;
                TEST_ASSERT_TRUE_MESSAGE(blocks * s.words <= POOL_WORDS, mode.name);
                TEST_ASSERT_TRUE_MESSAGE(s.words > 8, mode.name);  // longer than the PIO FIFO
                TEST_ASSERT_TRUE_MESSAGE(s.divider >= 1 && s.divider <= 65535, mode.name);
                // Interrupt-fed signals leave the CPU at least 10 us per block.
                if (s.live || s.everyN)
                    TEST_ASSERT_TRUE_MESSAGE(uint64_t(s.words) * 10 * s.divider >= 2000, mode.name);
            }
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_glitch);
    RUN_TEST(test_dropout);
    RUN_TEST(test_burst_ten_pulses_at_each_repetition_period);
    RUN_TEST(test_jitter_offset_stays_in_range_and_goes_both_ways);
    RUN_TEST(test_jitter_edges_move_within_the_limit);
    RUN_TEST(test_prbs_is_maximal_length_with_clock_and_marker);
    RUN_TEST(test_uart_err_one_bad_stop_bit_in_n_frames);
    RUN_TEST(test_trigger_hint_threshold_catches_only_the_fault);
    RUN_TEST(test_trigger_hint_only_for_rare_events);
    RUN_TEST(test_every_combination_fits_the_pool);
    return UNITY_END();
}
