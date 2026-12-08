#include "engine.h"

#include <Arduino.h>
#include <hardware/dma.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/structs/bus_ctrl.h>

#include "queue.h"

namespace engine {
namespace {

constexpr uint32_t PIN_MASK = 7u << PIN_BASE;

PIO const pio = pio0;
uint sm, offset;
uint dataCh, ctrlCh;
uint16_t instruction;
pio_program_t program;

sig::Signal current;
BlockQueue queue;
const uint32_t *volatile nextRead;  // the control channel loads this
bool running = false;
int claimed = -1;  // block handed out by freeBlock()

void __not_in_flash_func(onBlockDone)() {
    if (!(dma_hw->ints0 & (1u << dataCh))) return;
    dma_hw->ints0 = 1u << dataCh;
    nextRead = current.block[queue.advance()];
}

}  // namespace

void begin() {
    // The whole PIO program is one instruction that wraps onto itself.
    instruction = pio_encode_out(pio_pins, 3);
    program.instructions = &instruction;
    program.length = 1;
    program.origin = -1;
    offset = pio_add_program(pio, &program);
    sm = pio_claim_unused_sm(pio, true);

    for (uint pin = PIN_BASE; pin < PIN_BASE + 3; pin++) {
        pio_gpio_init(pio, pin);
        gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);
        gpio_set_slew_rate(pin, GPIO_SLEW_RATE_FAST);
    }
    pio_sm_set_pins_with_mask(pio, sm, 0, PIN_MASK);
    pio_sm_set_consecutive_pindirs(pio, sm, PIN_BASE, 3, true);

    dataCh = dma_claim_unused_channel(true);
    ctrlCh = dma_claim_unused_channel(true);
    bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_R_BITS | BUSCTRL_BUS_PRIORITY_DMA_W_BITS;

    // Shared, because the core's Wire library also hooks DMA_IRQ_0.
    irq_add_shared_handler(DMA_IRQ_0, onBlockDone, PICO_SHARED_IRQ_HANDLER_HIGHEST_ORDER_PRIORITY);
    irq_set_priority(DMA_IRQ_0, PICO_HIGHEST_IRQ_PRIORITY);
    irq_set_enabled(DMA_IRQ_0, true);
}

void start(const sig::Signal &signal) {
    stop();
    current = signal;
    queue.start(signal.everyN, signal.live);
    claimed = -1;

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_out_pins(&c, PIN_BASE, 3);
    sm_config_set_out_shift(&c, true, true, 30);  // right, autopull, 10 samples
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_wrap(&c, offset, offset);
    sm_config_set_clkdiv_int_frac(&c, signal.divider, 0);  // integer: no jitter
    pio_sm_init(pio, sm, offset, &c);

    nextRead = current.block[queue.queued];

    dma_channel_config d = dma_channel_get_default_config(dataCh);
    channel_config_set_transfer_data_size(&d, DMA_SIZE_32);
    channel_config_set_read_increment(&d, true);
    channel_config_set_write_increment(&d, false);
    channel_config_set_dreq(&d, pio_get_dreq(pio, sm, true));
    channel_config_set_chain_to(&d, ctrlCh);
    channel_config_set_high_priority(&d, true);
    dma_channel_configure(dataCh, &d, &pio->txf[sm], current.block[queue.playing], current.words,
                          false);

    // Restarts the data channel by writing its read address.
    dma_channel_config k = dma_channel_get_default_config(ctrlCh);
    channel_config_set_transfer_data_size(&k, DMA_SIZE_32);
    channel_config_set_read_increment(&k, false);
    channel_config_set_write_increment(&k, false);
    channel_config_set_high_priority(&k, true);
    dma_channel_configure(ctrlCh, &k, &dma_hw->ch[dataCh].al3_read_addr_trig, &nextRead, 1, false);

    if (current.everyN || current.live) {
        dma_hw->ints0 = 1u << dataCh;
        dma_channel_set_irq0_enabled(dataCh, true);
    }
    dma_channel_start(dataCh);
    while (pio_sm_is_tx_fifo_empty(pio, sm)) tight_loop_contents();
    pio_sm_set_enabled(pio, sm, true);
    running = true;
}

void stop() {
    if (!running) return;
    dma_channel_set_irq0_enabled(dataCh, false);
    // RP2040-E13: disable both channels before aborting a chained pair.
    hw_clear_bits(&dma_hw->ch[ctrlCh].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    hw_clear_bits(&dma_hw->ch[dataCh].al1_ctrl, DMA_CH0_CTRL_TRIG_EN_BITS);
    dma_channel_abort(ctrlCh);
    dma_channel_abort(dataCh);
    dma_hw->ints0 = 1u << dataCh;
    pio_sm_set_enabled(pio, sm, false);
    pio_sm_clear_fifos(pio, sm);
    pio_sm_set_pins_with_mask(pio, sm, 0, PIN_MASK);
    running = false;
}

uint32_t *freeBlock() {
    if (!running || !current.live) return nullptr;
    claimed = queue.freeBlock();
    return claimed < 0 ? nullptr : current.block[claimed];
}

void commit() {
    if (claimed >= 0) queue.commit(claimed);
    claimed = -1;
}

}  // namespace engine
