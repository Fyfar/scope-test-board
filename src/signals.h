// Signal definitions and sample-block builders. No Arduino or SDK headers:
// this file is compiled and tested on the host too.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace sig {

constexpr uint32_t SYS_HZ = 200000000;
constexpr size_t POOL_WORDS = 40000;
constexpr uint32_t SAMPLES_PER_WORD = 10;  // 3 bits each: OUT0 = bit 0

enum Mode : uint8_t {
    SQUARE, PWM, UART, SPI, I2C, WS2812, MANCHESTER, CAN,
    GLITCH, DROPOUT, BURST, JITTER, PRBS, UART_ERR, MODE_COUNT
};

struct Selection {
    Mode mode;
    uint8_t speed;
    uint8_t variant;
};

struct ModeInfo {
    const char *name;
    const uint32_t *hz;  // frequency or bit rate per speed
    const char *const *speeds;
    uint8_t speedCount;
    uint8_t defaultSpeed;
    const char *const *variants;
    uint8_t variantCount;
    uint8_t defaultVariant;
    const char *pins[3];
};

const ModeInfo &info(Mode mode);

// What the engine plays. everyN == 0 and !live: loop block[0].
// everyN > 1: block[0], with block[1] once in every everyN blocks.
// live: the three blocks carry successive messages.
struct Signal {
    uint32_t divider;  // system clocks per sample
    uint32_t words;    // length of each block
    uint32_t *block[3];
    uint32_t everyN;
    bool live;
};

// Packs samples into words. With a null buffer it only counts.
class Writer {
public:
    explicit Writer(uint32_t *buf) : buf_(buf) {}
    void run(uint8_t sample, uint32_t count);
    void put(uint8_t sample) { run(sample, 1); }
    void pad(uint32_t total);  // repeat the last sample up to `total`
    uint32_t count() const { return n_; }

private:
    uint32_t *buf_;
    uint32_t n_ = 0, word_ = 0, shift_ = 0;  // tracked to avoid dividing
    uint8_t last_ = 0;
};

// Smallest repeat count that makes `len` a whole number of words and at least
// `minWords` long.
uint32_t repeatsFor(uint32_t len, uint32_t minWords);

// Fills `pool` and describes the result. False if it does not fit.
bool build(const Selection &sel, uint32_t *pool, size_t poolWords, Signal &out);

// Writes message number n into a block of a live signal that build() filled.
void buildMessage(const Selection &sel, uint32_t n, uint32_t *block);

// Variant text as shown on the display (PWM shows the achieved duty).
void variantText(const Selection &sel, char *out, size_t size);

// Scope trigger that catches the fault of a rare-event mode (one display row),
// or nullptr for the other modes.
const char *triggerHint(const Selection &sel);

// Edge displacement in samples, in [-maxSamples, +maxSamples], from a random word.
int jitterOffset(uint32_t random, int maxSamples);

}  // namespace sig
