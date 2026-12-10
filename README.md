# Scope test board

Firmware for a Waveshare RP2040-Zero that puts known test signals on three pins:
clocks, PWM, UART, SPI, I2C, WS2812, Manchester, CAN, and a few faults that are
hard to catch. Two buttons pick the signal and a small OLED shows what is playing.

<img src="images/board.jpg" width="420" alt="The board on a perfboard: an RP2040-Zero, an OLED showing GLITCH mode and two push buttons">

The finished board in GLITCH mode. The screen shows the speed, how often the
glitch comes, a trigger to try and what each output carries.

## Why it exists

I wanted to see what a cheap oscilloscope can really do. Checking its bandwidth,
triggers and protocol decoders takes a signal you already know, including odd
ones such as a single missing pulse among 10,000 good ones. An RP2040 can make
all of these, and the parts cost very little.

The goal was as few output pins as possible, so every mode uses the same three
and you never have to move probes to a different header.

## On a scope

My scope is limited, and my board is a simple hand-wired one that isn't a great
design for fast signals. The square wave below is far from ideal because of both,
but the board still works.

![GLITCH mode: a square wave with one narrow spike in the middle of a low half](images/glitch.png)

GLITCH at 100 kHz. A pulse width trigger catches the 20 ns spike in the low half.

![DROPOUT mode: a square wave with one pulse missing](images/dropout.png)

DROPOUT at 100 kHz. One pulse is missing, so the signal stays low for 15 us. The
trigger is a low pulse longer than 10 us.

![A 10 MHz square wave with heavy overshoot and ringing](images/square-10mhz.png)

SQUARE at 10 MHz, about the fastest my scope still draws as something like a
square. The firmware goes up to 100 MHz. The pin puts out 3.3 V, so the
overshoot and ringing come from the way to the screen, most likely the probe's
ground lead and the wiring.

![Decoded UART messages with a counter that goes up by one](images/uart-decode.png)

UART at 115200 baud, decoded. The number at the end goes up with each message.

![Decoded CAN frames with ID 123 and a matching CRC](images/can-decode.png)

CAN at 500 kbit/s, decoded. Every CRC matches and the counter in the last two
bytes has no gaps.

## Parts

- Waveshare RP2040-Zero
- SSD1306 128x64 OLED, I2C, address 0x3C
- two push buttons
- three resistors, 47 to 100 ohm (mine are 62 ohm)

## Wiring

| Zero pin | Connect to |
|---|---|
| GP2 | button A, other side to GND |
| GP3 | button B, other side to GND |
| GP4 | OLED SDA |
| GP5 | OLED SCL |
| GP6 | OUT0, through a resistor |
| GP7 | OUT1, through a resistor |
| GP8 | OUT2, through a resistor |
| 3V3 | OLED VCC |
| GND | OLED, buttons, probe ground |

**The outputs are 3.3 V push-pull, in I2C mode too. Do not connect them to a live
bus or to anything else that drives the same line.** They are not RS-232 levels.

## Controls

| Press | Action |
|---|---|
| A short | next mode |
| A long (0.6 s) | outputs on or off |
| B short | next speed |
| B long (0.6 s) | next variant |
| hold B, press A | previous mode |

Long presses act while you are still holding the button. If holding B has already
changed the variant when you press A, the board undoes that change and then goes
back a mode.

The board starts in SQUARE at 1 kHz with the outputs on. Each mode remembers its
speed and variant until you remove power.

## Flash a ready-made build

Download the `.uf2` file from the
[latest release](https://github.com/Fyfar/scope-test-board/releases/latest).
Hold BOOT while you plug the board in, then copy the file to the USB drive that
appears. The board restarts and runs it.

## Build from source

You need [PlatformIO](https://platformio.org/). The first build downloads the
toolchain.

```sh
pio test -e native   # run the tests on your computer
pio run              # build the firmware
pio run -t upload    # flash it
```

For the first flash, hold BOOT while you plug the board in. You can also copy
`.pio/build/waveshare_rp2040_zero/firmware.uf2` to the USB drive that appears.

The firmware runs the chip at 200 MHz, a speed Raspberry Pi has certified for
the RP2040. It prints the system clock once on USB serial.

## Modes

### Clocks

| Mode | OUT0 | OUT1 | OUT2 |
|---|---|---|---|
| SQUARE | 1 Hz to 100 MHz | copy, inverted, or 5 ns late (10 kHz and up) | square at 1/10 of the rate |
| PWM | 1 kHz, 100 kHz, 1 MHz, 10 MHz | inverted | pulse at the start of a period or sweep |

SQUARE steps through 1, 10, 100 Hz, 1, 10, 100 kHz, 1, 10, 25, 50 and 100 MHz.
PWM duty is 1, 10, 25, 50, 75, 90 % or a sweep. At 10 MHz one step is 5 ns, so
"1 %" becomes 5 % and the display shows 5 %.

### Protocols

`<n>` is a message number. It starts at 0 when the signal starts and goes up by
one per message, so a jump on the scope means it missed some. The text counter
wraps after 999999, and the two-byte counter after 65535.

| Mode | OUT0 / OUT1 / OUT2 | Sends | Speeds | Variants |
|---|---|---|---|---|
| UART | TX / low / high during message | `Hello, scope! Sample: 000042` CR LF | 9600, 115200, 1M, 10M baud | 8N1, 8E1, inverted |
| SPI | SCK / MOSI / CS (active low) | `A5 5A 00 FF`, then `<n>`, MSB first | 100 kHz, 1, 10, 50 MHz | modes 0 to 3 |
| I2C | SCL / SDA / high during transaction | write to 0x50: `00 DE AD`, then `<n>` | 100 kHz, 400 kHz, 1 MHz | ACK, NACK (address only) |
| WS2812 | data / low / high during data | 8 LEDs, 300 us reset | 800 kbit/s | RGB shifting, white, off |
| MANCHESTER | data / bit clock / high during frame | `55 55`, then `Hello 000042`, MSB first | 1, 5 Mbit/s | IEEE 802.3, G.E. Thomas |
| CAN | RXD / inverted RXD / high during frame | ID 0x123: `DE AD BE EF 00 00`, then `<n>` | 125k, 250k, 500k, 1M bit/s | ACK, no ACK |

I2C and CAN need no device on the other end. The board draws the ACK bits itself.

CAN sends standard (11-bit ID) frames with bit stuffing and a valid CRC. These
are 3.3 V logic levels as seen on a transceiver's RXD pin (dominant is low), not
the CAN_H and CAN_L bus pair. In your scope's decoder, pick RX/TX or CAN_L for
OUT0, or CAN_H for OUT1.

### Hard to analyze

Most of these put the faulty signal on OUT0, a clean copy on OUT1 and a marker
on OUT2, so you can check what the scope caught.

| Mode | OUT0 | Speeds | Variants |
|---|---|---|---|
| GLITCH | square with a rare 20 ns spike in the low half | 100 kHz, 1 MHz, 10 MHz | 1 in 100, 10k or 1M periods |
| DROPOUT | square with a rare missing pulse | same | same |
| BURST | 10 pulses, then silence | same | every 200 us, 1 ms or 10 ms |
| JITTER | square with wandering edges, evenly spread | same | up to 5 ns or 20 ns |
| PRBS | pseudo-random bits (OUT1 is the bit clock, OUT2 the sequence start) | 100k, 1M, 10M bit/s | PRBS7, 9 or 15 |
| UART-ERR | digits 0 to 9 at 8N1, some with a low stop bit | 9600, 115200, 1M baud | 1 in 10, 100 or 1000 frames |

## Catching the rare ones

In GLITCH, DROPOUT, BURST and UART-ERR the display suggests a trigger, for
example `TRIG +pulse <35ns`. `+pulse` and `-pulse` are pulse width triggers on
OUT0 for a high or a low pulse.

Put the scope in Normal trigger mode, not Auto, and set the level to about 1.6 V.

For GLITCH, use a positive pulse width trigger on OUT0, shorter than 35 ns. The
normal high pulse is at least 50 ns at every speed, so only the spike matches.

For DROPOUT and BURST, use a negative pulse width (or timeout) trigger on OUT0:

| Speed | Trigger when low for longer than |
|---|---|
| 100 kHz | 10 us |
| 1 MHz | 1 us |
| 10 MHz | 100 ns |

For UART-ERR, or if your scope has no pulse width trigger, use the rising edge of
OUT2. That shows whether the scope can display the fault, even if it can't
trigger on it.

The spike is 20 ns because the scope I built this for has a 10 ns minimum on its
pulse trigger. To test a faster scope, lower `GLITCH_SAMPLES` in
`src/signals.cpp`. One step is 5 ns.

## Good to know

The outputs are fast, so the wiring shows. On my hand-wired board a 10 MHz square
rings by about 0.7 V on each side of the 3.3 V swing. These changes made it
better, roughly in this order:

- Keep the ground short. Use a spring tip or a short wire from the probe to a GND
  pad next to the pin. A long ground clip adds ringing of its own, and it is the
  first thing to fix.
- Run a thick or doubled ground wire from the board to the probe point, and keep
  every output wire close to a ground wire.
- Put a 0.1 uF ceramic and a 4.7 uF capacitor between 3V3 and GND, as close to the
  RP2040 as you can. Three pins switching at once draw short current spikes, and
  the capacitors supply them.
- Fit the series resistor right at the pin, not at the far end of the wire. 62 ohm
  worked, and 100 to 150 ohm should damp the ringing more at the cost of rounder
  edges at 50 and 100 MHz.
- Drive strength and slew rate matter little. Dropping the pins from 12 mA to 2 mA
  cut Vpp by 0.6 to 0.8 V, but it also weakens the fast modes, so the
  firmware keeps 12 mA and fast slew. Slow slew made no visible difference.

Scope settings can fool you too:

- At a slow timebase the scope samples every few tens of nanoseconds, far apart
  compared to the edge ringing. Now and then one sample lands on a ring and you
  see a lone spike that looks like a glitch. Zoom in on an edge at 50 to 100 ns/div
  and it shows up on every edge. The Vpp and Max readings are only comparable at
  the same timebase.
- A x1 probe has a few MHz of bandwidth and hides the ringing. Use x10.
- With AC coupling the scope removes the DC level, so Max reads about 1.65 V lower
  than it should. Use DC coupling when you measure levels.

## How it works

Every mode is a pattern of 3-bit samples in RAM. A one-instruction PIO program
copies the samples to the pins and two chained DMA channels keep it fed, so the
CPU is not involved in edge timing. The clock divider is always a whole number,
which keeps the signals free of divider jitter.

The signal builders and button logic are plain C++ with no Arduino headers, so
the tests run on a computer and check the waveforms sample by sample. Not every
mode and speed has been checked on a real scope yet.

## See also

[wasspaul/sig_gen](https://github.com/wasspaul/sig_gen) is another RP2040 signal
generator, controlled over serial.

## License

[MIT](LICENSE)
