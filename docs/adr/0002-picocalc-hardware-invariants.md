# PicoCalc + Pimoroni Pico Plus 2 W Hardware Invariants

On real ClockworkPi PicoCalc + Pimoroni Pico Plus 2 W (RP2350B) hardware, three non-obvious driver invariants are mandatory: `picocalc_psram_init()` runs before `stdio_init_all()` with zero XIP Flash (`.rodata`) references while `QMI_DIRECT_CSR_EN_BITS` is set; SPI1 LCD refresh stays permanently in 8-bit mode using double-buffered scanline DMA (never toggling `spi_set_format()` 8-bit ↔ 16-bit per frame); and I2C1 Southbridge keyboard FIFO polling is paced to 50 ms with 100 ms/byte timeout and 2-byte readback after backlight writes.

## Consequences

- Any `.rodata` constant array loaded inside `picocalc_psram_init()` causes an immediate HardFault before USB or display init; keep an automated disassembly check for zero `0x100xxxxx` references inside `picocalc_psram_init`.
- Switching SPI1 word width per frame toggles the RP2350 PL022 SSP enable bit, glitching SCK and folding ST7365P address windows across boots.
- Unthrottled 10 kHz I2C1 polling starves the STM32F103 Southbridge's key-matrix scan loop.
