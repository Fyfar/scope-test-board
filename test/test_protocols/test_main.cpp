#include <stdio.h>
#include <string>
#include <vector>
#include "../helpers.h"

using namespace sig;

void setUp() {}
void tearDown() {}

// Live signals: three equal blocks, each at least 250 us long.
static void checkLive(const Signal &s) {
    TEST_ASSERT_TRUE(s.live);
    TEST_ASSERT_TRUE(uint64_t(s.words) * 10 * s.divider >= SYS_HZ / 4000);
    TEST_ASSERT_TRUE(s.block[1] == s.block[0] + s.words && s.block[2] == s.block[1] + s.words);
}

// ---------------------------------------------------------------------- UART

static std::string decodeUart(const uint32_t *block, uint32_t words, bool parity, bool inverted) {
    auto tx = pin(block, words, 0), sync = pin(block, words, 2);
    if (inverted)
        for (int &b : tx) b = !b;
    std::string text;
    size_t i = 0;
    while (i < tx.size()) {
        if (tx[i]) {
            i++;
            continue;
        }
        int byte = 0, ones = 0;
        for (int b = 0; b < 8; b++) {
            byte |= tx[i + 1 + b] << b;
            ones += tx[i + 1 + b];
        }
        size_t stop = i + 9;
        if (parity) TEST_ASSERT_EQUAL_INT_MESSAGE(ones & 1, tx[stop++], "even parity");
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, tx[stop], "stop bit");
        for (size_t k = i; k <= stop; k++) TEST_ASSERT_EQUAL_INT_MESSAGE(1, sync[k], "frame sync");
        text += char(byte);
        i = stop + 1;
    }
    TEST_ASSERT_EQUAL_INT(0, sync.front());
    TEST_ASSERT_EQUAL_INT(0, sync.back());
    return text;
}

static std::string uartMessage(uint32_t n) {
    char buf[40];
    snprintf(buf, sizeof(buf), "Hello, scope! Sample: %06u\r\n", unsigned(n));
    return buf;
}

static void test_uart_every_speed_and_variant_decodes() {
    for (uint8_t sp = 0; sp < info(UART).speedCount; sp++) {
        for (uint8_t v = 0; v < info(UART).variantCount; v++) {
            Signal s = make(UART, sp, v);
            checkLive(s);
            checkRate(s, 1, info(UART).hz[sp]);
            for (uint32_t k = 0; k < 3; k++) {
                std::string got = decodeUart(s.block[k], s.words, v == 1, v == 2);
                TEST_ASSERT_EQUAL_STRING(uartMessage(k).c_str(), got.c_str());
                for (int bit : pin(s.block[k], s.words, 1)) TEST_ASSERT_EQUAL_INT(0, bit);
            }
        }
    }
}

static void test_uart_counter_increments_and_wraps() {
    Signal s = make(UART, 1, 0);
    buildMessage({UART, 1, 0}, 42, s.block[0]);
    TEST_ASSERT_EQUAL_STRING(uartMessage(42).c_str(),
                             decodeUart(s.block[0], s.words, false, false).c_str());
    buildMessage({UART, 1, 0}, 1000007, s.block[0]);
    TEST_ASSERT_EQUAL_STRING(uartMessage(7).c_str(),
                             decodeUart(s.block[0], s.words, false, false).c_str());
}

// ----------------------------------------------------------------------- SPI

static std::vector<int> decodeSpi(const uint32_t *block, uint32_t words, int mode) {
    auto sck = pin(block, words, 0), mosi = pin(block, words, 1), cs = pin(block, words, 2);
    const int cpol = mode >> 1, cpha = mode & 1;
    const int sampleLevel = !(cpol ^ cpha);  // data is read on the edge into this level
    std::vector<int> bytes;
    int byte = 0, count = 0, selects = 0;
    for (size_t i = 1; i < sck.size(); i++) {
        if (cs[i]) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(cpol, sck[i], "idle clock");
            continue;
        }
        selects += cs[i - 1];
        if (sck[i] != sck[i - 1] && sck[i] == sampleLevel) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(mosi[i - 1], mosi[i], "data stable at edge");
            byte = byte << 1 | mosi[i];
            if (++count % 8 == 0) bytes.push_back(byte & 0xFF);
        }
    }
    TEST_ASSERT_EQUAL_INT(1, selects);
    TEST_ASSERT_EQUAL_INT(48, count);
    return bytes;
}

static void checkBytes(const std::vector<int> &got, std::vector<int> expected) {
    TEST_ASSERT_EQUAL_UINT32(expected.size(), got.size());
    for (size_t i = 0; i < got.size(); i++) TEST_ASSERT_EQUAL_HEX8(expected[i], got[i]);
}

static void test_spi_every_speed_and_mode_decodes() {
    for (uint8_t sp = 0; sp < info(SPI).speedCount; sp++) {
        for (uint8_t mode = 0; mode < 4; mode++) {
            Signal s = make(SPI, sp, mode);
            checkLive(s);
            checkRate(s, 2, info(SPI).hz[sp]);
            for (int k = 0; k < 3; k++)
                checkBytes(decodeSpi(s.block[k], s.words, mode), {0xA5, 0x5A, 0, 0xFF, 0, k});
        }
    }
    Signal s = make(SPI, 1, 0);
    buildMessage({SPI, 1, 0}, 0x12345, s.block[0]);  // 16 bit counter
    checkBytes(decodeSpi(s.block[0], s.words, 0), {0xA5, 0x5A, 0, 0xFF, 0x23, 0x45});
}

// ----------------------------------------------------------------------- I2C

struct I2cResult {
    int starts = 0, stops = 0;
    std::vector<int> bytes, acks;  // ack: 0 = acknowledged
};

static I2cResult decodeI2c(const uint32_t *block, uint32_t words) {
    auto scl = pin(block, words, 0), sda = pin(block, words, 1), trig = pin(block, words, 2);
    I2cResult r;
    bool inside = false;
    int value = 0, count = 0;
    for (size_t i = 1; i < scl.size(); i++) {
        if (scl[i] && scl[i - 1] && sda[i] != sda[i - 1]) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(1, trig[i], "start/stop inside trigger");
            inside = !sda[i];
            sda[i] ? r.stops++ : r.starts++;
            count = value = 0;
        } else if (inside && scl[i] && !scl[i - 1]) {
            if (count++ < 8) {
                value = value << 1 | sda[i];
            } else {
                r.bytes.push_back(value);
                r.acks.push_back(sda[i]);
                count = value = 0;
            }
        }
    }
    return r;
}

static void test_i2c_ack_and_nack() {
    for (uint8_t sp = 0; sp < info(I2C).speedCount; sp++) {
        Signal s = make(I2C, sp, 0);
        checkLive(s);
        checkRate(s, 4, info(I2C).hz[sp]);
        for (int k = 0; k < 3; k++) {
            I2cResult r = decodeI2c(s.block[k], s.words);
            TEST_ASSERT_EQUAL_INT(1, r.starts);
            TEST_ASSERT_EQUAL_INT(1, r.stops);
            checkBytes(r.bytes, {0xA0, 0x00, 0xDE, 0xAD, 0x00, k});
            for (int ack : r.acks) TEST_ASSERT_EQUAL_INT(0, ack);
        }
        s = make(I2C, sp, 1);
        I2cResult r = decodeI2c(s.block[0], s.words);
        TEST_ASSERT_EQUAL_INT(1, r.starts);
        TEST_ASSERT_EQUAL_INT(1, r.stops);
        checkBytes(r.bytes, {0xA0});
        TEST_ASSERT_EQUAL_INT(1, r.acks[0]);
    }
}

// -------------------------------------------------------------------- WS2812

static std::vector<int> decodeWs(const uint32_t *block, uint32_t words) {
    auto din = pin(block, words, 0), sync = pin(block, words, 2);
    std::vector<int> bytes;
    int value = 0;
    for (int bit = 0; bit < 192; bit++) {
        int high = 0;
        while (high < 25 && din[bit * 25 + high]) high++;
        TEST_ASSERT_TRUE_MESSAGE(high == 8 || high == 16, "0.4 or 0.8 us high");
        for (int i = high; i < 25; i++) TEST_ASSERT_EQUAL_INT(0, din[bit * 25 + i]);
        TEST_ASSERT_EQUAL_INT(1, sync[bit * 25]);
        value = value << 1 | (high == 16);
        if (bit % 8 == 7) bytes.push_back(value & 0xFF);
    }
    for (size_t i = 4800; i < din.size(); i++) TEST_ASSERT_EQUAL_INT(0, din[i] | sync[i]);
    TEST_ASSERT_TRUE_MESSAGE(din.size() - 4800 >= 5600, "reset >= 280 us");
    return bytes;
}

static void test_ws2812_pattern_shifts_and_fixed_variants() {
    const int rgb[3][3] = {{0, 255, 0}, {255, 0, 0}, {0, 0, 255}};  // sent as G R B
    Signal s = make(WS2812, 0, 0);
    checkLive(s);
    TEST_ASSERT_EQUAL_UINT32(10, s.divider);  // 50 ns samples, 25 per bit
    for (int n = 0; n < 3; n++) {
        auto got = decodeWs(s.block[n], s.words);
        for (int led = 0; led < 8; led++)
            for (int c = 0; c < 3; c++)
                TEST_ASSERT_EQUAL_INT(rgb[(led + n) % 3][c], got[led * 3 + c]);
    }
    s = make(WS2812, 0, 1);
    for (int b : decodeWs(s.block[0], s.words)) TEST_ASSERT_EQUAL_INT(255, b);
    s = make(WS2812, 0, 2);
    for (int b : decodeWs(s.block[0], s.words)) TEST_ASSERT_EQUAL_INT(0, b);
}

// ---------------------------------------------------------------- Manchester

static std::string decodeManchester(const uint32_t *block, uint32_t words, bool thomas) {
    auto data = pin(block, words, 0), clk = pin(block, words, 1), sync = pin(block, words, 2);
    std::string out;
    int value = 0, count = 0;
    size_t i = 0;
    while (i < sync.size() && !sync[i]) i++;
    for (; i + 1 < sync.size() && sync[i]; i += 2) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, clk[i], "clock rises at bit start");
        TEST_ASSERT_EQUAL_INT(0, clk[i + 1]);
        TEST_ASSERT_TRUE_MESSAGE(data[i] != data[i + 1], "mid-bit transition");
        value = value << 1 | (thomas ? data[i] : data[i + 1]);
        if (++count % 8 == 0) out += char(value & 0xFF);
    }
    TEST_ASSERT_EQUAL_INT(0, count % 8);
    return out;
}

static void test_manchester_both_polarities() {
    for (uint8_t sp = 0; sp < info(MANCHESTER).speedCount; sp++) {
        for (uint8_t v = 0; v < 2; v++) {
            Signal s = make(MANCHESTER, sp, v);
            checkLive(s);
            checkRate(s, 2, info(MANCHESTER).hz[sp]);
            std::string got = decodeManchester(s.block[2], s.words, v);
            TEST_ASSERT_EQUAL_STRING("UUHello 000002", got.c_str());  // 0x55 = 'U'
        }
    }
}

// ----------------------------------------------------------------------- CAN

// Reads one frame as a receiver would: destuff, check the CRC and the tail.
static void checkCan(const uint32_t *block, uint32_t words, uint32_t n, bool ack) {
    auto rxd = pin(block, words, 0), inv = pin(block, words, 1), sync = pin(block, words, 2);
    for (size_t k = 0; k < rxd.size(); k++) {
        TEST_ASSERT_EQUAL_INT(!rxd[k], inv[k]);
        if (!sync[k]) TEST_ASSERT_EQUAL_INT_MESSAGE(1, rxd[k], "idle is recessive");
    }
    size_t i = 0;
    while (i < sync.size() && !sync[i]) i++;

    std::vector<int> f;  // start of frame up to the end of the CRC
    int run = 0, last = -1;
    while (f.size() < 19 + 64 + 15) {
        const int b = rxd[i++];
        if (run == 5) {
            TEST_ASSERT_TRUE_MESSAGE(b != last, "stuff bit");
            last = b, run = 1;
            continue;
        }
        run = b == last ? run + 1 : 1;
        last = b;
        f.push_back(b);
    }
    if (run == 5) TEST_ASSERT_TRUE_MESSAGE(rxd[i++] != last, "stuff bit after CRC");

    TEST_ASSERT_EQUAL_INT_MESSAGE(1, rxd[i], "CRC delimiter");
    TEST_ASSERT_EQUAL_INT_MESSAGE(!ack, rxd[i + 1], "ACK slot");
    for (int k = 2; k < 10; k++) TEST_ASSERT_EQUAL_INT_MESSAGE(1, rxd[i + k], "end of frame");
    TEST_ASSERT_EQUAL_INT(1, sync[i + 9]);
    TEST_ASSERT_EQUAL_INT(0, sync[i + 10]);

    auto value = [&f](int from, int length) {
        uint32_t v = 0;
        for (int k = from; k < from + length; k++) v = v << 1 | f[k];
        return v;
    };
    TEST_ASSERT_EQUAL_HEX32(0, value(0, 1));
    TEST_ASSERT_EQUAL_HEX32(0x123, value(1, 11));
    TEST_ASSERT_EQUAL_HEX32(0, value(12, 3));  // RTR, IDE, r0
    TEST_ASSERT_EQUAL_HEX32(8, value(15, 4));
    const uint8_t data[] = {0xDE, 0xAD, 0xBE, 0xEF, 0, 0, uint8_t(n >> 8), uint8_t(n)};
    for (int k = 0; k < 8; k++) TEST_ASSERT_EQUAL_HEX32(data[k], value(19 + 8 * k, 8));

    // Long division by x^15+x^14+x^10+x^8+x^7+x^4+x^3+1 leaves no remainder.
    for (size_t k = 0; k + 15 < f.size(); k++)
        if (f[k])
            for (int j = 0; j < 16; j++) f[k + j] ^= (0xC599 >> (15 - j)) & 1;
    for (int bit : f) TEST_ASSERT_EQUAL_INT_MESSAGE(0, bit, "CRC");
}

static void test_can_every_speed_and_variant_decodes() {
    TEST_ASSERT_EQUAL_UINT8(4, info(CAN).speedCount);
    TEST_ASSERT_EQUAL_UINT32(500000, info(CAN).hz[info(CAN).defaultSpeed]);
    for (uint8_t sp = 0; sp < info(CAN).speedCount; sp++) {
        for (uint8_t v = 0; v < 2; v++) {
            Signal s = make(CAN, sp, v);
            checkLive(s);
            checkRate(s, 1, info(CAN).hz[sp]);
            for (uint32_t k = 0; k < 3; k++) checkCan(s.block[k], s.words, k, v == 0);
        }
    }
}

// Bit stuffing makes the frame length depend on the data.
static void test_can_every_counter_value_fits_its_block() {
    const Signal s = make(CAN, 3, 0);
    std::vector<uint32_t> block(s.block[0], s.block[0] + s.words);
    block.resize(s.words + 4, 0xDEADBEEF);
    for (uint32_t n = 0; n < 65536; n++) {
        buildMessage({CAN, 3, 0}, n, block.data());
        for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_HEX32(0xDEADBEEF, block[s.words + k]);
        checkCan(block.data(), s.words, n, true);
    }
}

// ------------------------------------------------------------ all live modes

// The main loop has one block time to write a message, so it must not spend it
// on the idle gap, which is the same in every message.
static void test_rewriting_a_message_leaves_the_idle_gap_alone() {
    for (Mode m : {UART, SPI, I2C, MANCHESTER, CAN}) {
        const uint8_t fastest = info(m).speedCount - 1;
        const Signal s = make(m, fastest, 0);
        std::vector<uint32_t> block(s.block[0], s.block[0] + s.words);
        block.back() = 0x12345678;
        buildMessage({m, fastest, 0}, 7, block.data());
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(0x12345678, block.back(), info(m).name);
    }
}

// Whatever message a block held before, rewriting it gives the same result.
static void test_rewritten_block_does_not_depend_on_the_old_message() {
    for (Mode m : {UART, SPI, I2C, WS2812, MANCHESTER, CAN}) {
        for (uint8_t sp = 0; sp < info(m).speedCount; sp++) {
            for (uint8_t v = 0; v < info(m).variantCount; v++) {
                const Signal s = make(m, sp, v);
                for (uint32_t n : {1u, 54321u}) {
                    std::vector<uint32_t> a(s.block[0], s.block[0] + s.words),
                        b(s.block[2], s.block[2] + s.words);
                    buildMessage({m, sp, v}, n, a.data());
                    buildMessage({m, sp, v}, n, b.data());
                    TEST_ASSERT_EQUAL_HEX32_ARRAY_MESSAGE(a.data(), b.data(), s.words, info(m).name);
                }
            }
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_rewriting_a_message_leaves_the_idle_gap_alone);
    RUN_TEST(test_rewritten_block_does_not_depend_on_the_old_message);
    RUN_TEST(test_can_every_speed_and_variant_decodes);
    RUN_TEST(test_can_every_counter_value_fits_its_block);
    RUN_TEST(test_uart_every_speed_and_variant_decodes);
    RUN_TEST(test_uart_counter_increments_and_wraps);
    RUN_TEST(test_spi_every_speed_and_mode_decodes);
    RUN_TEST(test_i2c_ack_and_nack);
    RUN_TEST(test_ws2812_pattern_shifts_and_fixed_variants);
    RUN_TEST(test_manchester_both_polarities);
    return UNITY_END();
}
