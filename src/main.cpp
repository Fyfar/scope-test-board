#include <Arduino.h>
#include <GyverOLED.h>
#include <hardware/clocks.h>

#include "controls.h"
#include "engine.h"

static constexpr uint8_t PIN_BUTTON_A = 2, PIN_BUTTON_B = 3;  // to ground
// OLED: SDA GP4, SCL GP5 (the board's default Wire pins).

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled;
static Buttons buttons;
static Panel panel;

static uint32_t pool[sig::POOL_WORDS];
static sig::Selection selection;
static uint32_t blockWords, nextMessage;

static void draw() {
    const sig::ModeInfo &mode = sig::info(selection.mode);
    char variant[22];
    sig::variantText(selection, variant, sizeof(variant));

    oled.clear();
    oled.setScale(2);
    oled.setCursor(0, 0);
    oled.print(mode.name);
    oled.setScale(1);
    oled.setCursor(0, 2);
    oled.print(mode.speeds[selection.speed]);
    oled.setCursor(0, 3);
    oled.print(variant);
    oled.setCursor(0, 4);
    if (!panel.outputsOn())
        oled.print(F("*** OUTPUTS OFF ***"));
    else if (const char *hint = sig::triggerHint(selection))
        oled.print(hint);
    for (int i = 0; i < 3; i++) {
        oled.setCursor(0, 5 + i);
        oled.printf("OUT%d GP%u  %s", i, engine::PIN_BASE + i, mode.pins[i]);
    }
    oled.update();
}

static void apply() {
    engine::stop();
    selection = panel.selection();
    draw();  // before starting, so the loop is free to feed live signals
    if (!panel.outputsOn()) return;
    sig::Signal signal;
    if (!sig::build(selection, pool, sig::POOL_WORDS, signal)) return;
    blockWords = signal.words;
    nextMessage = 3;  // build() filled messages 0..2
    engine::start(signal);
}

void setup() {
    Serial.begin(115200);
    pinMode(PIN_BUTTON_A, INPUT_PULLUP);
    pinMode(PIN_BUTTON_B, INPUT_PULLUP);
    oled.init();
    Wire.setClock(400000);
    engine::begin();
    apply();
}

void loop() {
    bool changed = true;
    switch (buttons.update(digitalRead(PIN_BUTTON_A) == LOW, digitalRead(PIN_BUTTON_B) == LOW,
                           millis())) {
        case Action::NextMode: panel.nextMode(); break;
        case Action::PreviousMode: panel.previousMode(); break;
        case Action::PreviousModeUndoVariant:
            panel.previousVariant();
            panel.previousMode();
            break;
        case Action::ToggleOutputs: panel.toggleOutputs(); break;
        case Action::NextSpeed: changed = panel.nextSpeed(); break;
        case Action::NextVariant: changed = panel.nextVariant(); break;
        case Action::None: changed = false; break;
    }
    if (changed) apply();

    if (uint32_t *block = engine::freeBlock()) {
        sig::buildMessage(selection, nextMessage++, block, blockWords);
        engine::commit();
    }

    static bool reported = false;
    if (!reported && Serial) {
        Serial.printf("sys clock %lu Hz\n", (unsigned long)clock_get_hz(clk_sys));
        reported = true;
    }
}
