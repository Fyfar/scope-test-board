#include "signals.h"

#include <stdio.h>

namespace sig {

void Writer::run(uint8_t sample, uint32_t count) {
    if (!count) return;
    last_ = sample & 7;
    n_ += count;
    if (!buf_) return;
    // Whole words are filled directly: live blocks are mostly idle and have to
    // be rebuilt within one block time.
    const uint32_t full = last_ * 0x09249249u;  // sample repeated 10 times
    while (count) {
        if (!shift_ && count >= SAMPLES_PER_WORD) {
            buf_[word_++] = full;
            count -= SAMPLES_PER_WORD;
            continue;
        }
        if (!shift_) buf_[word_] = 0;
        buf_[word_] |= uint32_t(last_) << shift_;
        shift_ += 3;
        if (shift_ == 3 * SAMPLES_PER_WORD) {
            shift_ = 0;
            word_++;
        }
        count--;
    }
}

void Writer::pad(uint32_t total) {
    if (total > n_) run(last_, total - n_);
}

static uint32_t gcd(uint32_t a, uint32_t b) {
    while (b) {
        uint32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

uint32_t repeatsFor(uint32_t len, uint32_t minWords) {
    uint32_t base = SAMPLES_PER_WORD / gcd(len, SAMPLES_PER_WORD);
    uint32_t reps = base;
    while (reps * len < minWords * SAMPLES_PER_WORD) reps += base;
    return reps;
}

// ---------------------------------------------------------------- mode table

namespace {

#define LIST(a) a, uint8_t(sizeof(a) / sizeof(a[0]))

const uint32_t SQUARE_HZ[] = {1,       10,       100,      1000,     10000,    100000,
                              1000000, 10000000, 25000000, 50000000, 100000000};
const char *const SQUARE_S[] = {"1 Hz",  "10 Hz",  "100 Hz", "1 kHz",  "10 kHz", "100 kHz",
                                "1 MHz", "10 MHz", "25 MHz", "50 MHz", "100 MHz"};
const char *const SQUARE_V[] = {"OUT1 copy", "OUT1 inverted", "OUT1 +5ns"};

const uint32_t PWM_HZ[] = {1000, 100000, 1000000, 10000000};
const char *const PWM_S[] = {"1 kHz", "100 kHz", "1 MHz", "10 MHz"};
const char *const PWM_V[] = {"duty 1%", "duty 10%", "duty 25%", "duty 50%",
                             "duty 75%", "duty 90%", "sweep"};

const uint32_t UART_HZ[] = {9600, 115200, 1000000, 10000000};
const char *const UART_S[] = {"9600 baud", "115200 baud", "1M baud", "10M baud"};
const char *const UART_V[] = {"8N1", "8E1", "8N1 inverted"};

const uint32_t SPI_HZ[] = {100000, 1000000, 10000000, 50000000};
const char *const SPI_S[] = {"100 kHz", "1 MHz", "10 MHz", "50 MHz"};
const char *const SPI_V[] = {"mode 0", "mode 1", "mode 2", "mode 3"};

const uint32_t I2C_HZ[] = {100000, 400000, 1000000};
const char *const I2C_S[] = {"100 kHz", "400 kHz", "1 MHz"};
const char *const I2C_V[] = {"ACK", "NACK"};

const uint32_t WS_HZ[] = {800000};
const char *const WS_S[] = {"800 kbit/s"};
const char *const WS_V[] = {"RGB shift", "white", "off"};

const uint32_t MAN_HZ[] = {1000000, 5000000};
const char *const MAN_S[] = {"1 Mbit/s", "5 Mbit/s"};
const char *const MAN_V[] = {"IEEE 802.3", "G.E. Thomas"};

const uint32_t CAN_HZ[] = {125000, 250000, 500000, 1000000};
const char *const CAN_S[] = {"125 kbit/s", "250 kbit/s", "500 kbit/s", "1 Mbit/s"};
const char *const CAN_V[] = {"ACK", "no ACK"};

const uint32_t STRESS_HZ[] = {100000, 1000000, 10000000};
const char *const STRESS_S[] = {"100 kHz", "1 MHz", "10 MHz"};
const char *const RARE_V[] = {"1 in 100", "1 in 10k", "1 in 1M"};
const char *const BURST_V[] = {"every 200us", "every 1ms", "every 10ms"};
const char *const JITTER_V[] = {"+-5 ns", "+-20 ns"};

const uint32_t PRBS_HZ[] = {100000, 1000000, 10000000};
const char *const PRBS_S[] = {"100 kbit/s", "1 Mbit/s", "10 Mbit/s"};
const char *const PRBS_V[] = {"PRBS7", "PRBS9", "PRBS15"};

const uint32_t ERR_HZ[] = {9600, 115200, 1000000};
const char *const ERR_S[] = {"9600 baud", "115200 baud", "1M baud"};
const char *const ERR_V[] = {"1 in 10", "1 in 100", "1 in 1000"};

// name, hz, speeds, count, default, variants, count, default, pin roles
const ModeInfo MODES[MODE_COUNT] = {
    {"SQUARE", SQUARE_HZ, LIST(SQUARE_S), 3, LIST(SQUARE_V), 0, {"SIG", "2ND", "f/10"}},
    {"PWM", PWM_HZ, LIST(PWM_S), 0, LIST(PWM_V), 3, {"PWM", "INV", "SYNC"}},
    {"UART", UART_HZ, LIST(UART_S), 1, LIST(UART_V), 0, {"TX", "-", "FRAME"}},
    {"SPI", SPI_HZ, LIST(SPI_S), 1, LIST(SPI_V), 0, {"SCK", "MOSI", "CS"}},
    {"I2C", I2C_HZ, LIST(I2C_S), 0, LIST(I2C_V), 0, {"SCL", "SDA", "TRIG"}},
    {"WS2812", WS_HZ, LIST(WS_S), 0, LIST(WS_V), 0, {"DIN", "-", "FRAME"}},
    {"MANCHESTER", MAN_HZ, LIST(MAN_S), 0, LIST(MAN_V), 0, {"DATA", "CLK", "FRAME"}},
    {"CAN", CAN_HZ, LIST(CAN_S), 2, LIST(CAN_V), 0, {"RXD", "INV", "FRAME"}},
    {"GLITCH", STRESS_HZ, LIST(STRESS_S), 1, LIST(RARE_V), 0, {"SIG", "REF", "EVENT"}},
    {"DROPOUT", STRESS_HZ, LIST(STRESS_S), 1, LIST(RARE_V), 0, {"SIG", "REF", "EVENT"}},
    {"BURST", STRESS_HZ, LIST(STRESS_S), 1, LIST(BURST_V), 0, {"BURST", "REF", "START"}},
    {"JITTER", STRESS_HZ, LIST(STRESS_S), 1, LIST(JITTER_V), 0, {"SIG", "REF", "START"}},
    {"PRBS", PRBS_HZ, LIST(PRBS_S), 1, LIST(PRBS_V), 0, {"DATA", "CLK", "START"}},
    {"UART-ERR", ERR_HZ, LIST(ERR_S), 1, LIST(ERR_V), 0, {"TX", "REF", "BAD"}},
};

// Static looping patterns are tiled at least this long, so DMA reloads are rare.
constexpr uint32_t MIN_STATIC_WORDS = 512;

uint8_t bits(bool out0, bool out1, bool out2) { return out0 | (out1 << 1) | (out2 << 2); }

uint32_t hzOf(const Selection &s) { return MODES[s.mode].hz[s.speed]; }

// ------------------------------------------------------------------- SQUARE

uint32_t squarePeriod(uint32_t hz) {  // samples
    if (hz >= 10000) return SYS_HZ / hz;
    return hz == 1 ? 4000 : hz == 10 ? 400 : 200;
}

void emitSquare(const Selection &s, Writer &w) {
    const uint32_t p = squarePeriod(hzOf(s)), len = 10 * p;
    for (uint32_t i = 0; i < len; i++) {
        bool a = i % p < p / 2;
        bool b = a;
        if (s.variant == 1) b = !a;
        if (s.variant == 2) b = (i + p - 1) % p < p / 2;  // one sample late
        w.put(bits(a, b, i < len / 2));
    }
}

// ---------------------------------------------------------------------- PWM

const uint8_t PWM_DUTY[] = {1, 10, 25, 50, 75, 90};  // then sweep
constexpr uint8_t PWM_SWEEP = 6;

uint32_t pwmPeriod(uint32_t hz) { return hz == 10000000 ? 20 : 200; }  // samples

uint32_t pwmHigh(const Selection &s) {  // nearest achievable, never zero
    const uint32_t high = (PWM_DUTY[s.variant] * pwmPeriod(hzOf(s)) + 50) / 100;
    return high ? high : 1;
}

void emitPwmPeriod(Writer &w, uint32_t period, uint32_t high, bool mark) {
    const uint32_t marker = period >= 200 ? period / 20 : 1;
    for (uint32_t i = 0; i < period; i++)
        w.put(bits(i < high, i >= high, mark && i < marker));
}

void emitPwm(const Selection &s, Writer &w) {
    const uint32_t p = pwmPeriod(hzOf(s));
    if (s.variant == PWM_SWEEP) {
        for (uint32_t high = 1; high < p; high++) emitPwmPeriod(w, p, high, high == 1);
    } else {
        emitPwmPeriod(w, p, pwmHigh(s), true);
    }
}

// ---------------------------------------------------------------- protocols
// Each message ends in the bus idle state; Writer::pad() holds it from there.

// One UART frame, one sample per bit. `stop` false makes a framing error.
struct UartFrame {
    uint16_t bits;
    uint8_t length;
};

UartFrame uartFrame(uint8_t byte, bool evenParity, bool stop) {
    uint16_t f = byte << 1;  // start bit is the 0 below the data, LSB first
    uint8_t length = 9;
    if (evenParity) f |= __builtin_parity(byte) << length++;
    f |= uint16_t(stop) << length++;
    return {f, length};
}

void emitUart(const Selection &s, uint32_t n, Writer &w) {
    const bool parity = s.variant == 1, inverted = s.variant == 2;
    const uint8_t idle = bits(!inverted, 0, 0);
    char text[40];
    snprintf(text, sizeof(text), "Hello, scope! Sample: %06u\r\n", unsigned(n % 1000000));

    w.run(idle, 4);
    for (const char *c = text; *c; c++) {
        const UartFrame f = uartFrame(*c, parity, true);
        for (int i = 0; i < f.length; i++)
            w.put(bits(((f.bits >> i) & 1) != inverted, 0, 1));
    }
    w.run(idle, 16);
}

// SCK on OUT0, MOSI on OUT1, CS on OUT2; two samples per bit.
void emitSpi(const Selection &s, uint32_t n, Writer &w) {
    const bool cpol = s.variant >> 1, cpha = s.variant & 1;
    const uint8_t data[] = {0xA5, 0x5A, 0x00, 0xFF, uint8_t(n >> 8), uint8_t(n)};

    w.run(bits(cpol, 0, 1), 4);
    w.run(bits(cpol, 0, 0), 2);
    for (uint8_t byte : data) {
        for (int i = 7; i >= 0; i--) {
            const bool d = (byte >> i) & 1;
            w.put(bits(cpha ? !cpol : cpol, d, 0));
            w.put(bits(cpha ? cpol : !cpol, d, 0));
        }
    }
    w.run(bits(cpol, 0, 0), 2);
    w.run(bits(cpol, 0, 1), 4);
}

// SCL on OUT0, SDA on OUT1, trigger on OUT2; four samples per bit, SDA only
// changes while SCL is low (except start and stop).
void i2cByte(Writer &w, uint8_t byte, bool ack) {
    const uint16_t nine = (byte << 1) | !ack;
    for (int i = 8; i >= 0; i--) {
        const bool d = (nine >> i) & 1;
        w.put(bits(0, d, 1));
        w.run(bits(1, d, 1), 2);
        w.put(bits(0, d, 1));
    }
}

void emitI2c(const Selection &s, uint32_t n, Writer &w) {
    const bool ack = s.variant == 0;
    w.run(bits(1, 1, 0), 4);
    w.run(bits(1, 1, 1), 2);
    w.run(bits(1, 0, 1), 2);  // start
    w.put(bits(0, 0, 1));
    i2cByte(w, 0x50 << 1, ack);
    if (ack) {
        const uint8_t data[] = {0x00, 0xDE, 0xAD, uint8_t(n >> 8), uint8_t(n)};
        for (uint8_t byte : data) i2cByte(w, byte, true);
    }
    w.put(bits(0, 0, 1));
    w.run(bits(1, 0, 1), 2);
    w.run(bits(1, 1, 1), 2);  // stop
    w.run(bits(1, 1, 0), 4);
}

// 8 LEDs, GRB, MSB first. 20 MHz samples: 25 per bit, 16 high for 1, 8 for 0.
void emitWs2812(const Selection &s, uint32_t n, Writer &w) {
    static const uint8_t RGB[3][3] = {{0, 255, 0}, {255, 0, 0}, {0, 0, 255}};
    for (uint32_t led = 0; led < 8; led++) {
        for (int c = 0; c < 3; c++) {
            const uint8_t byte = s.variant == 0 ? RGB[(led + n) % 3][c] : s.variant == 1 ? 255 : 0;
            for (int i = 7; i >= 0; i--) {
                const uint32_t high = (byte >> i) & 1 ? 16 : 8;
                w.run(bits(1, 0, 1), high);
                w.run(bits(0, 0, 1), 25 - high);
            }
        }
    }
    w.run(bits(0, 0, 0), 6000);  // 300 us reset
}

// Data on OUT0, bit clock on OUT1; two samples per bit.
void emitManchester(const Selection &s, uint32_t n, Writer &w) {
    const bool thomas = s.variant == 1;
    char text[20];
    snprintf(text, sizeof(text), "UUHello %06u", unsigned(n % 1000000));  // 'U' = 0x55

    w.run(0, 16);
    for (const char *c = text; *c; c++) {
        for (int i = 7; i >= 0; i--) {
            const bool first = ((*c >> i) & 1) == thomas;  // IEEE 802.3: 1 rises mid-bit
            w.put(bits(first, 1, 1));
            w.put(bits(!first, 0, 1));
        }
    }
    w.run(0, 16);
}

// CAN 2.0A, one sample per bit. OUT0 is the logic level on a transceiver's RXD
// (dominant low), OUT1 its inverse, OUT2 high during the frame.
// Bit stuffing makes frames differ in length, so each message is padded to a
// fixed size: 8 idle + at most 132 frame bits, then idle.
constexpr uint32_t CAN_MESSAGE_BITS = 160;

void emitCan(const Selection &s, uint32_t n, Writer &w) {
    const uint8_t data[] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, uint8_t(n >> 8), uint8_t(n)};
    const auto level = [](bool recessive) { return bits(recessive, !recessive, 1); };
    uint16_t crc = 0;
    bool last = true;
    int run = 0;
    // After five equal bits the opposite one is inserted.
    const auto stuffed = [&](bool bit) {
        w.put(level(bit));
        run = bit == last ? run + 1 : 1;
        last = bit;
        if (run == 5) {
            last = !bit;
            run = 1;
            w.put(level(last));
        }
    };
    const auto field = [&](uint32_t value, int length) {  // MSB first, in the CRC
        for (int i = length - 1; i >= 0; i--) {
            const bool bit = (value >> i) & 1;
            const bool feedback = bit != (crc >> 14);
            crc = (crc << 1) & 0x7FFF;
            if (feedback) crc ^= 0x4599;
            stuffed(bit);
        }
    };

    w.run(bits(1, 0, 0), 8);
    field(0, 1);      // start of frame
    field(0x123, 11);
    field(0, 3);      // RTR, IDE, r0
    field(8, 4);      // data length
    for (uint8_t byte : data) field(byte, 8);
    const uint16_t sum = crc;
    for (int i = 14; i >= 0; i--) stuffed((sum >> i) & 1);
    w.put(level(1));              // CRC delimiter
    w.put(level(s.variant == 1));  // ACK slot, drawn by the board itself
    w.run(level(1), 8);           // ACK delimiter and end of frame
    w.put(bits(1, 0, 0));
    w.pad(CAN_MESSAGE_BITS);
}

// ------------------------------------------------------------------- stress
// OUT0 = signal under test, OUT1 = clean reference, OUT2 = marker. These run at
// the full 200 MHz, so one sample is 5 ns.

uint32_t glitchPeriods(const Selection &s) { return hzOf(s) == 100000 ? 10 : 100; }

// Spike width in 5 ns samples. 20 ns is twice the shortest pulse trigger on a
// cheap scope; lower it to test a faster one.
constexpr uint32_t GLITCH_SAMPLES = 4;

// GLITCH and DROPOUT. The event block spoils its middle period.
void emitGlitch(const Selection &s, bool event, Writer &w) {
    const uint32_t p = SYS_HZ / hzOf(s), periods = glitchPeriods(s);
    const uint32_t spike = p * 3 / 4 - GLITCH_SAMPLES / 2;  // centred in the low half
    for (uint32_t k = 0; k < periods; k++) {
        const bool hit = event && k == periods / 2;
        for (uint32_t i = 0; i < p; i++) {
            const bool ref = i < p / 2;
            bool out = ref;
            if (hit && s.mode == GLITCH && i >= spike && i < spike + GLITCH_SAMPLES) out = true;
            if (hit && s.mode == DROPOUT) out = false;
            w.put(bits(out, ref, hit));
        }
    }
}

// 100 us blocks: ten pulses in the event block, silence otherwise.
void emitBurst(const Selection &s, bool event, Writer &w) {
    const uint32_t p = SYS_HZ / hzOf(s);
    for (uint32_t i = 0; i < SYS_HZ / 10000; i++) {
        const bool ref = i % p < p / 2;
        w.put(bits(event && i < 10 * p && ref, ref, event && i < p));
    }
}

// Both edges of every period move; the nominal rising edge sits a quarter
// period in, so no displaced edge falls outside the pattern.
void emitJitter(const Selection &s, Writer &w) {
    const uint32_t p = SYS_HZ / hzOf(s), periods = hzOf(s) == 100000 ? 100 : 1000;
    const int max = s.variant == 0 ? 1 : 4;  // 5 ns or 20 ns
    uint32_t random = 0x2545F491;            // fixed seed: same pattern each time
    auto next = [&random] {                  // xorshift32
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    for (uint32_t k = 0; k < periods; k++) {
        const uint32_t rise = p / 4 + jitterOffset(next(), max);
        const uint32_t fall = p / 4 + p / 2 + jitterOffset(next(), max);
        for (uint32_t i = 0; i < p; i++)
            w.put(bits(i >= rise && i < fall, i >= p / 4 && i < p / 4 + p / 2, k == 0 && i < p));
    }
}

// Fibonacci LFSR: PRBS7 x^7+x^6+1, PRBS9 x^9+x^5+1, PRBS15 x^15+x^14+1.
void emitPrbs(const Selection &s, Writer &w) {
    static const uint8_t ORDER[] = {7, 9, 15}, TAP[] = {6, 5, 14};
    const uint32_t n = ORDER[s.variant], tap = TAP[s.variant], mask = (1u << n) - 1;
    uint32_t state = mask;
    for (uint32_t k = 0; k < mask; k++) {
        const uint32_t bit = ((state >> (n - 1)) ^ (state >> (tap - 1))) & 1;
        state = ((state << 1) | bit) & mask;
        w.put(bits(bit, 0, k == 0));
        w.put(bits(bit, 1, k == 0));
    }
}

// Ten frames, digits 0-9; the event block gives one of them a low stop bit.
void emitUartErr(bool event, Writer &w) {
    for (int f = 0; f < 10; f++) {
        const bool bad = event && f == 5;
        const UartFrame out = uartFrame('0' + f, false, !bad), ref = uartFrame('0' + f, false, true);
        w.run(bits(1, 1, 0), 2);  // idle, so the receiver can resynchronise
        for (int i = 0; i < out.length; i++)
            w.put(bits((out.bits >> i) & 1, (ref.bits >> i) & 1, bad));
    }
}

// How many blocks go by per event block (0: not a rare-event mode).
uint32_t blocksPerEvent(const Selection &s) {
    static const uint32_t RARE[] = {100, 10000, 1000000}, BURST_BLOCKS[] = {2, 10, 100},
                          FRAMES[] = {10, 100, 1000};
    switch (s.mode) {
        case GLITCH:
        case DROPOUT:
            return RARE[s.variant] / glitchPeriods(s);
        case BURST:
            return BURST_BLOCKS[s.variant];
        case UART_ERR:
            return FRAMES[s.variant] / 10;
        default:
            return 0;
    }
}

bool isLive(Mode m) {
    return m == UART || m == SPI || m == I2C || m == WS2812 || m == MANCHESTER || m == CAN;
}

// ----------------------------------------------------------------- dispatch

// System clocks per sample (0: unknown mode).
uint32_t dividerFor(const Selection &s) {
    switch (s.mode) {
        case SQUARE:
            return SYS_HZ / (hzOf(s) * squarePeriod(hzOf(s)));
        case PWM:
            return SYS_HZ / (hzOf(s) * pwmPeriod(hzOf(s)));
        case UART:
        case CAN:
        case UART_ERR:  // one sample per bit, rounded to the nearest divider
            return (SYS_HZ + hzOf(s) / 2) / hzOf(s);
        case SPI:
        case MANCHESTER:
        case PRBS:  // two samples per bit
            return SYS_HZ / (2 * hzOf(s));
        case I2C:
            return SYS_HZ / (4 * hzOf(s));
        case WS2812:
            return SYS_HZ / (25 * hzOf(s));
        case GLITCH:
        case DROPOUT:
        case BURST:
        case JITTER:
            return 1;
        default:
            return 0;
    }
}

// One frame. `arg` is the message number (live) or 1 for the event block.
void emit(const Selection &s, uint32_t arg, Writer &w) {
    switch (s.mode) {
        case SQUARE:
            emitSquare(s, w);
            break;
        case PWM:
            emitPwm(s, w);
            break;
        case UART:
            emitUart(s, arg, w);
            break;
        case SPI:
            emitSpi(s, arg, w);
            break;
        case I2C:
            emitI2c(s, arg, w);
            break;
        case WS2812:
            emitWs2812(s, arg, w);
            break;
        case MANCHESTER:
            emitManchester(s, arg, w);
            break;
        case CAN:
            emitCan(s, arg, w);
            break;
        case GLITCH:
        case DROPOUT:
            emitGlitch(s, arg, w);
            break;
        case BURST:
            emitBurst(s, arg, w);
            break;
        case JITTER:
            emitJitter(s, w);
            break;
        case PRBS:
            emitPrbs(s, w);
            break;
        case UART_ERR:
            emitUartErr(arg, w);
            break;
        default:
            break;
    }
}

}  // namespace

const ModeInfo &info(Mode mode) { return MODES[mode]; }

bool build(const Selection &s, uint32_t *pool, size_t poolWords, Signal &out) {
    out = Signal{};
    out.divider = dividerFor(s);
    if (!out.divider) return false;

    Writer counter(nullptr);
    emit(s, 0, counter);
    uint32_t len = counter.count();

    if (isLive(s.mode)) {
        // At least 250 us, so the main loop can write the next message in time
        // (about 100 us at the fastest speeds), and longer than the 8 word PIO
        // FIFO.
        const uint32_t minLen = (SYS_HZ / 4000 + out.divider - 1) / out.divider;
        if (len < minLen) len = minLen;
        if (len < 16 * SAMPLES_PER_WORD) len = 16 * SAMPLES_PER_WORD;
        out.words = (len + SAMPLES_PER_WORD - 1) / SAMPLES_PER_WORD;
        if (3 * out.words > poolWords) return false;
        out.live = true;
        for (uint32_t k = 0; k < 3; k++) {
            out.block[k] = pool + k * out.words;
            Writer w(out.block[k]);
            emit(s, k, w);
            w.pad(out.words * SAMPLES_PER_WORD);
        }
        return true;
    }

    if (const uint32_t every = blocksPerEvent(s)) {
        // Never tiled: that would change how often the event comes round.
        out.words = len / SAMPLES_PER_WORD;
        out.everyN = every > 1 ? every : 0;
        const uint32_t blocks = every > 1 ? 2 : 1;
        if (blocks * out.words > poolWords) return false;
        for (uint32_t k = 0; k < blocks; k++) {
            out.block[k] = pool + k * out.words;
            Writer w(out.block[k]);
            emit(s, k == blocks - 1, w);  // the last one carries the event
        }
        return true;
    }

    const uint32_t reps = repeatsFor(len, MIN_STATIC_WORDS);
    out.words = reps * len / SAMPLES_PER_WORD;
    if (out.words > poolWords) return false;
    out.block[0] = pool;
    Writer w(pool);
    for (uint32_t r = 0; r < reps; r++) emit(s, 0, w);
    return true;
}

void buildMessage(const Selection &s, uint32_t n, uint32_t *block) {
    Writer w(block);
    emit(s, n, w);
    // Finish the last word only. Every message of a signal has the same length,
    // so the idle gap that build() wrote after it is still right.
    w.pad((w.count() + SAMPLES_PER_WORD - 1) / SAMPLES_PER_WORD * SAMPLES_PER_WORD);
}

const char *triggerHint(const Selection &s) {
    // A missing pulse, or the silence before a burst: low for longer than usual.
    static const char *const GAP[] = {"TRIG -pulse >10us", "TRIG -pulse >1us",
                                      "TRIG -pulse >100ns"};
    switch (s.mode) {
        case GLITCH:
            return "TRIG +pulse <35ns";
        case DROPOUT:
        case BURST:
            return GAP[s.speed];
        case UART_ERR:
            return "TRIG OUT2 rising";
        default:
            return nullptr;
    }
}

// Uniform: every offset in the range is equally likely, so a scope's jitter
// histogram is a flat band.
int jitterOffset(uint32_t random, int maxSamples) {
    return int(random % (2 * maxSamples + 1)) - maxSamples;
}

void variantText(const Selection &s, char *out, size_t size) {
    if (s.mode == PWM && s.variant < PWM_SWEEP)
        snprintf(out, size, "duty %u%%", unsigned(pwmHigh(s) * 100 / pwmPeriod(hzOf(s))));
    else
        snprintf(out, size, "%s", MODES[s.mode].variants[s.variant]);
}

}  // namespace sig
