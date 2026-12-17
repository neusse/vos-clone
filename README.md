# V OS Clone for ClockworkPi PicoCalc (Pimoroni Pico Plus 2 W)

A C work-alike of [Volos Projects' V OS](https://volosprojects.net/#welcome) targeting the **ClockworkPi PicoCalc** upgraded with a **Pimoroni Pico Plus 2 W** (RP2350B, 16 MB Flash, 8 MB QMI PSRAM, CYW43439 Wi-Fi/BT), plus a matching **SDL2 desktop simulator** for fast iteration.

## Targets

1. **PicoCalc RP2350 Firmware (`vos_picocalc.uf2`)**
   - Built via WSL2 using `arm-none-eabi-gcc` and Pico SDK 2.2.0 (`PICO_BOARD=pimoroni_pico_plus2_w_rp2350`).
   - Drivers included:
     - 320×320 SPI1 ST7365P/ILI9488 LCD (`GP10`–`GP15`) with 16-bit DMA flush
     - STM32F103 I2C1 Keyboard / Backlight / Battery controller (`GP6` SDA, `GP7` SCL, addr `0x1F`)
     - 8 MB onboard QMI PSRAM (`GPIO 47` / `XIP_CS1` at `0x11000000`)
     - Dual PWM stereo audio (`GP26`, `GP27`)

2. **SDL2 Desktop Simulator (`vos_sim`)**
   - Runs the exact same GUI, window manager, and apps in a 640×640 (2× scaled) window via WSLg.

## Building (from WSL2)

```bash
# Desktop Simulator
./build_sim.sh
./build-sim/vos_sim

# PicoCalc + Pimoroni Pico Plus 2 W (.uf2)
./build_picocalc.sh
# Flash build-picocalc/vos_picocalc.uf2 to RPI-RP2350
```

## Controls

| Input | Action |
| :--- | :--- |
| `F1` | Toggle Virtual Mouse Cursor mode (`CUR` / `KEY`) |
| `F2` | Open / close `[V OS]` Apps menu |
| `Arrows` (in `CUR` mode) | Move pointer (`Shift` + Arrows for fast move) |
| `Enter` / `Space` (in `CUR` mode) | Left click / Right click |
| `Alt + Tab` | Cycle open windows |
| `Alt + Esc` | Close focused window |
| Mouse (Simulator / future BT mouse) | Drag titlebars, click icons/buttons, right-click desktop |
