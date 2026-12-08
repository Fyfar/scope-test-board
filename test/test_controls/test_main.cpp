#include <unity.h>
#include "../../src/controls.h"

using namespace sig;

void setUp() {}
void tearDown() {}

// Holds the button in one state for `ms`, counting what it reports.
struct Rig {
    Button b;
    uint32_t t = 0;
    int shorts = 0, longs = 0;
    void hold(bool down, uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
            Press p = b.update(down, t++);
            shorts += p == Press::Short;
            longs += p == Press::Long;
        }
    }
};

static void test_short_press_fires_once_on_release() {
    Rig r;
    r.hold(true, 100);
    TEST_ASSERT_EQUAL_INT(0, r.shorts);
    r.hold(false, 100);
    TEST_ASSERT_EQUAL_INT(1, r.shorts);
    TEST_ASSERT_EQUAL_INT(0, r.longs);
}

static void test_bouncing_contacts_give_one_press() {
    Rig r;
    for (int i = 0; i < 5; i++) { r.hold(true, 3); r.hold(false, 3); }
    r.hold(true, 100);
    for (int i = 0; i < 5; i++) { r.hold(false, 3); r.hold(true, 3); }
    r.hold(false, 100);
    TEST_ASSERT_EQUAL_INT(1, r.shorts);
}

static void test_long_press_fires_once_at_600ms() {
    Rig r;
    r.hold(true, 590);
    TEST_ASSERT_EQUAL_INT(0, r.longs);
    r.hold(true, 20);
    TEST_ASSERT_EQUAL_INT(1, r.longs);
    r.hold(true, 2400);
    r.hold(false, 100);
    TEST_ASSERT_EQUAL_INT(1, r.longs);
    TEST_ASSERT_EQUAL_INT(0, r.shorts);
}

static void test_startup_is_square_1khz_copy_on() {
    Panel p;
    Selection s = p.selection();
    TEST_ASSERT_EQUAL_INT(SQUARE, s.mode);
    TEST_ASSERT_EQUAL_STRING("1 kHz", info(SQUARE).speeds[s.speed]);
    TEST_ASSERT_EQUAL_UINT8(0, s.variant);
    TEST_ASSERT_TRUE(p.outputsOn());
}

static void test_modes_cycle_in_order_and_wrap() {
    const char *order[] = {"SQUARE", "PWM", "UART", "SPI", "I2C", "WS2812", "MANCHESTER",
                           "CAN", "GLITCH", "DROPOUT", "BURST", "JITTER", "PRBS", "UART-ERR", "SQUARE"};
    Panel p;
    for (const char *name : order) {
        TEST_ASSERT_EQUAL_STRING(name, info(p.selection().mode).name);
        p.nextMode();
    }
}

static void test_each_mode_remembers_speed_and_variant() {
    Panel p;
    p.nextMode();
    p.nextMode();  // UART
    p.nextSpeed();
    p.nextVariant();
    Selection set = p.selection();
    for (int i = 0; i < MODE_COUNT; i++) p.nextMode();
    TEST_ASSERT_EQUAL_UINT8(set.speed, p.selection().speed);
    TEST_ASSERT_EQUAL_UINT8(set.variant, p.selection().variant);
}

static void test_speed_and_variant_wrap() {
    Panel p;
    for (int i = 0; i < info(SQUARE).speedCount; i++) p.nextSpeed();
    TEST_ASSERT_EQUAL_UINT8(info(SQUARE).defaultSpeed, p.selection().speed);
    p.nextMode();  // PWM
    uint8_t v = p.selection().variant;
    for (int i = 0; i < info(PWM).variantCount; i++) p.nextVariant();
    TEST_ASSERT_EQUAL_UINT8(v, p.selection().variant);
}

static void test_single_speed_mode_reports_no_change() {
    Panel p;
    for (int i = 0; i < WS2812; i++) p.nextMode();
    TEST_ASSERT_FALSE(p.nextSpeed());
}

static void test_delay_variant_only_from_10khz() {
    Panel p;  // 1 kHz
    p.nextVariant();
    p.nextVariant();
    TEST_ASSERT_EQUAL_UINT8(0, p.selection().variant);  // copy, inverted, copy
    p.nextSpeed();  // 10 kHz
    p.nextVariant();
    p.nextVariant();
    TEST_ASSERT_EQUAL_UINT8(2, p.selection().variant);
    for (int i = 0; i < info(SQUARE).speedCount - 1; i++) p.nextSpeed();  // back to 1 kHz
    TEST_ASSERT_EQUAL_UINT8(0, p.selection().variant);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_short_press_fires_once_on_release);
    RUN_TEST(test_bouncing_contacts_give_one_press);
    RUN_TEST(test_long_press_fires_once_at_600ms);
    RUN_TEST(test_startup_is_square_1khz_copy_on);
    RUN_TEST(test_modes_cycle_in_order_and_wrap);
    RUN_TEST(test_each_mode_remembers_speed_and_variant);
    RUN_TEST(test_speed_and_variant_wrap);
    RUN_TEST(test_single_speed_mode_reports_no_change);
    RUN_TEST(test_delay_variant_only_from_10khz);
    return UNITY_END();
}
