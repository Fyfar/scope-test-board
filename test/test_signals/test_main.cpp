#include <unity.h>
#include "../helpers.h"
#include "../../src/queue.h"

using namespace sig;

void setUp() {}
void tearDown() {}

static void test_first_sample_is_lowest_bits() {
    uint32_t buf[1] = {0};
    Writer w(buf);
    w.put(5);
    w.put(2);
    w.run(0, 8);
    TEST_ASSERT_EQUAL_HEX32(5u | (2u << 3), buf[0]);
}

static void test_ten_samples_per_word_across_boundary() {
    uint32_t buf[4] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
    Writer w(buf);
    w.run(1, 7);
    w.run(6, 26);  // partial word, two whole words, partial word
    w.run(3, 7);
    TEST_ASSERT_EQUAL_UINT32(40, w.count());
    for (int i = 0; i < 40; i++)
        TEST_ASSERT_EQUAL_UINT8(i < 7 ? 1 : (i < 33 ? 6 : 3), sampleAt(buf, i));
}

static void test_pad_repeats_last_sample() {
    uint32_t buf[2];
    Writer w(buf);
    w.put(4);
    w.pad(20);
    TEST_ASSERT_EQUAL_UINT32(20, w.count());
    TEST_ASSERT_EQUAL_UINT8(4, sampleAt(buf, 19));
}

static void test_null_writer_only_counts() {
    Writer w(nullptr);
    w.run(1, 1234);
    TEST_ASSERT_EQUAL_UINT32(1234, w.count());
}

static void test_repeats_make_whole_words() {
    TEST_ASSERT_EQUAL_UINT32(10, repeatsFor(7, 1));      // 70 samples
    TEST_ASSERT_EQUAL_UINT32(5, repeatsFor(65534, 512));  // PRBS15
    TEST_ASSERT_EQUAL_UINT32(256, repeatsFor(20, 512));   // 100 MHz square
}


// Every period of a square wave on one pin: high for the first half.
static void checkSquare(const std::vector<int> &v, uint32_t period, uint32_t shift, bool invert) {
    for (uint32_t i = 0; i < v.size(); i++) {
        int expected = ((i + period - shift) % period) < period / 2;
        if (invert) expected = !expected;
        if (v[i] != expected) TEST_ASSERT_EQUAL_INT_MESSAGE(expected, v[i], "square sample");
    }
}

static void test_square_every_speed_has_exact_frequency() {
    const ModeInfo &m = info(SQUARE);
    TEST_ASSERT_EQUAL_UINT8(11, m.speedCount);
    for (uint8_t sp = 0; sp < m.speedCount; sp++) {
        Signal s = make(SQUARE, sp, 0);
        uint32_t period = SYS_HZ / s.divider / m.hz[sp];
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(SYS_HZ, uint64_t(period) * s.divider * m.hz[sp], m.speeds[sp]);
        TEST_ASSERT_TRUE(s.divider >= 1 && s.divider <= 65535);
        TEST_ASSERT_EQUAL_UINT32(0, (s.words * 10) % (period * 10));  // seamless loop
        checkSquare(pin(s.block[0], s.words, 0), period, 0, false);
        checkSquare(pin(s.block[0], s.words, 1), period, 0, false);
        checkSquare(pin(s.block[0], s.words, 2), period * 10, 0, false);  // sync = f/10
    }
}

static void test_square_fast_speeds_use_full_sample_rate() {
    for (uint8_t sp = 4; sp < 11; sp++) TEST_ASSERT_EQUAL_UINT32(1, make(SQUARE, sp, 0).divider);
}

static void test_square_inverted_and_delayed_second_channel() {
    Signal inv = make(SQUARE, 6, 1);  // 1 MHz
    checkSquare(pin(inv.block[0], inv.words, 1), 200, 0, true);
    Signal late = make(SQUARE, 6, 2);
    TEST_ASSERT_EQUAL_UINT32(1, late.divider);  // one sample = 5 ns
    checkSquare(pin(late.block[0], late.words, 0), 200, 0, false);
    checkSquare(pin(late.block[0], late.words, 1), 200, 1, false);
}


static void test_queue_plays_event_block_once_every_n() {
    BlockQueue q;
    q.start(5, false);
    int events = 0, last = -1;
    for (int k = 0; k < 50; k++) {  // q.playing is block number k
        if (q.playing == 1) {
            if (last >= 0) TEST_ASSERT_EQUAL_INT(5, k - last);
            last = k;
            events++;
        }
        q.advance();
    }
    TEST_ASSERT_EQUAL_INT(10, events);
}

static void test_queue_without_events_stays_on_block_zero() {
    BlockQueue q;
    q.start(0, false);
    for (int k = 0; k < 5; k++) TEST_ASSERT_EQUAL_UINT8(0, q.advance());
    TEST_ASSERT_EQUAL_UINT8(0, q.playing);
}

static void test_queue_live_messages_are_consecutive() {
    BlockQueue q;
    q.start(0, true);
    int content[3] = {0, 1, 2}, next = 3;
    for (int k = 0; k < 20; k++) {
        TEST_ASSERT_EQUAL_INT(k, content[q.playing]);
        q.advance();
        int i = q.freeBlock();
        TEST_ASSERT_TRUE(i >= 0 && i != q.playing && i != q.queued);
        content[i] = next++;
        q.commit(i);
        TEST_ASSERT_EQUAL_INT(-1, q.freeBlock());  // one message waiting
    }
}

static void test_queue_live_repeats_when_main_loop_is_late() {
    BlockQueue q;
    q.start(0, true);
    q.advance();  // playing 1, queued 2
    q.advance();  // playing 2, nothing built: repeat 2
    TEST_ASSERT_EQUAL_UINT8(2, q.playing);
    TEST_ASSERT_EQUAL_UINT8(2, q.queued);
    q.advance();
    TEST_ASSERT_EQUAL_UINT8(2, q.playing);
}


static const uint8_t DUTY[] = {1, 10, 25, 50, 75, 90};

static void test_pwm_duty_frequency_and_outputs() {
    for (uint8_t sp = 0; sp < info(PWM).speedCount; sp++) {
        for (uint8_t v = 0; v < 6; v++) {
            Signal s = make(PWM, sp, v);
            uint32_t p = sp == 3 ? 20 : 200;
            TEST_ASSERT_EQUAL_UINT32(SYS_HZ / (info(PWM).hz[sp] * p), s.divider);
            uint32_t high = (DUTY[v] * p + 50) / 100;
            if (!high) high = 1;
            auto a = pin(s.block[0], s.words, 0), b = pin(s.block[0], s.words, 1),
                 sync = pin(s.block[0], s.words, 2);
            for (uint32_t i = 0; i < a.size(); i++) {
                TEST_ASSERT_EQUAL_INT(i % p < high, a[i]);
                TEST_ASSERT_EQUAL_INT(!a[i], b[i]);
                TEST_ASSERT_EQUAL_INT(i % p < (p == 20 ? 1u : 10u), sync[i]);
            }
        }
    }
}

static void test_pwm_text_shows_achieved_duty() {
    char text[22];
    variantText({PWM, 3, 0}, text, sizeof(text));  // 1 % at 10 MHz
    TEST_ASSERT_EQUAL_STRING("duty 5%", text);
    variantText({PWM, 2, 0}, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("duty 1%", text);
    variantText({PWM, 0, 6}, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("sweep", text);
}

static void test_pwm_sweep_grows_one_step_per_period() {
    Signal s = make(PWM, 2, 6);  // 1 MHz
    auto a = pin(s.block[0], s.words, 0), sync = pin(s.block[0], s.words, 2);
    int pulses = 0;
    for (uint32_t period = 0; period < a.size() / 200; period++) {
        uint32_t width = 0;
        for (uint32_t i = 0; i < 200; i++) width += a[period * 200 + i];
        TEST_ASSERT_EQUAL_UINT32(period % 199 + 1, width);
        pulses += sync[period * 200];
        TEST_ASSERT_EQUAL_INT(period % 199 == 0, sync[period * 200]);
    }
    TEST_ASSERT_TRUE(pulses >= 1);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_first_sample_is_lowest_bits);
    RUN_TEST(test_ten_samples_per_word_across_boundary);
    RUN_TEST(test_pad_repeats_last_sample);
    RUN_TEST(test_null_writer_only_counts);
    RUN_TEST(test_repeats_make_whole_words);
    RUN_TEST(test_square_every_speed_has_exact_frequency);
    RUN_TEST(test_square_fast_speeds_use_full_sample_rate);
    RUN_TEST(test_square_inverted_and_delayed_second_channel);
    RUN_TEST(test_queue_plays_event_block_once_every_n);
    RUN_TEST(test_queue_without_events_stays_on_block_zero);
    RUN_TEST(test_queue_live_messages_are_consecutive);
    RUN_TEST(test_queue_live_repeats_when_main_loop_is_late);
    RUN_TEST(test_pwm_duty_frequency_and_outputs);
    RUN_TEST(test_pwm_text_shows_achieved_duty);
    RUN_TEST(test_pwm_sweep_grows_one_step_per_period);
    return UNITY_END();
}
