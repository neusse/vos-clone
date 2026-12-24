<div align="center">

<img src="./docs/assets/vos-clone-banner.svg" alt="V OS Clone for ClockworkPi PicoCalc" width="100%" />

# V OS Clone

A C work-alike of [Volos Projects' V OS](https://volosprojects.net/#welcome) for the **ClockworkPi PicoCalc** upgraded with a **Pimoroni Pico Plus 2 W** — complete with 14 apps, embedded MicroPython 1.24, VScript, Wi-Fi FTP, NTP RTC, BLE mouse support, and an SDL2 desktop simulator.

<p>
  <img src="https://img.shields.io/badge/Language-C11-00599C?style=flat-square" alt="C11">
  <img src="https://img.shields.io/badge/MCU-RP2350B%20%E2%80%A2%208MB%20PSRAM-0F766E?style=flat-square" alt="RP2350B 8MB PSRAM">
  <img src="https://img.shields.io/badge/Target-ClockworkPi%20PicoCalc-1D4ED8?style=flat-square" alt="ClockworkPi PicoCalc">
  <img src="https://img.shields.io/badge/MicroPython-v1.24.1-3776AB?style=flat-square" alt="MicroPython 1.24.1">
  <img src="https://img.shields.io/badge/Simulator-SDL2%20640%C3%97640-7C3AED?style=flat-square" alt="SDL2 Simulator">
  <img src="https://img.shields.io/badge/Host%20Tests-27%2F27%20Passing-15803D?style=flat-square" alt="27/27 Host Tests Passing">
</p>

<p>
  <a href="./docs/README.md"><strong>User Documentation</strong></a> •
  <a href="./docs/quickstart/picocalc.md">PicoCalc Quick Start</a> •
  <a href="./docs/quickstart/simulator.md">Simulator Quick Start</a> •
  <a href="https://github.com/neusse/vos-clone/releases/latest">Releases (UF2)</a> •
  <a href="./GLOSSARY.md">Glossary</a>
</p>

</div>

## Targets

1. **PicoCalc RP2350 Firmware (`vos_picocalc.uf2`)**
   - Built via WSL2 using `arm-none-eabi-gcc` and Pico SDK 2.2.0 (`PICO_BOARD=pimoroni_pico_plus2_w_rp2350`).
   - Drivers included:
     - 320×320 SPI1 ST7365P/ILI9488 LCD (`GP10`–`GP15`) with 16-bit DMA flush
     - STM32F103 I2C1 Southbridge keyboard / backlight / battery controller (`GP6` SDA, `GP7` SCL, addr `0x1F`)
     - 8 MB onboard QMI PSRAM (`GPIO 47` / `XIP_CS1` at `0x11000000`)
     - MicroSD SPI0 (`GP16`–`GP19`, FatFs LFN + real RTC timestamps)
     - CYW43439 Wi-Fi (WPA2 STA, lwIP, auto-NTP RP2350 AON RTC, passive FTP server) + Bluetooth HID mouse (BLE HOGP & Classic HID with TLV bond persistence)
     - Dual PWM stereo audio (`GP26`, `GP27`)

2. **SDL2 Desktop Simulator (`vos_sim`)**
   - Runs the exact same GUI, window manager, MicroPython VM, VScript engine, and apps in a 640×640 (2× scaled) window via WSLg.

3. **Host Unit Test Suite (`vos_tests`, `vos_vscript_tests`, `vos_sheet_tests`, `vos_python_tests`, `vos_cc_tests`)**
   - 27 pure-C host tests covering storage/path-jail, config persistence, NTP/FatFs time math, 24-bit BMP screenshots, FTP protocol state machine, VScript VM, Spreadsheet formulas, embedded MicroPython, and on-device C compiler + UI hooks.

## Built-in Apps & Features

| Category | Included |
| :--- | :--- |
| **Desktop & WM** | Movable/maximizable windows, categorized `[V OS]` menu, shared `Open`/`Save As`/`Confirm` modals, 4 themes, `F5`/`F10` 24-bit BMP screenshots (`/Images/`), live Taskbar (`WF`, `BT`, `CUR`/`KEY`, clock, battery) |
| **Utilities** | **Files** (SD explorer), **Text Pad**, **Spreadsheet** (`.sh` formulas `SUM`/`AVG`/`MIN`/`MAX`/`COUNT`), **Calculator**, **Timer & Stopwatch**, **FTP Server** (passive Wi-Fi FTP on port 21 with dedicated radio mode) |
| **Programming** | **Terminal** (embedded **MicroPython 1.24.1** REPL with 1 MB PSRAM heap + **on-device native ARM C compiler** `cc` with V OS UI hooks + shell commands) & **VScript** (Volos `.vs` compatible bytecode VM & editor) |
| **Games** | **Minesweeper**, **Breakout**, **Comets**, **Pinball** |
| **System** | **System Info** (CPU/PSRAM/SD/Wi-Fi/RTC/battery/backlight), **Settings** (General, Themes, Wi-Fi/NTP, Bluetooth Mouse pairing, toggleable USB serial debug log) |

## Building (from WSL2)

```bash
# Host Unit Tests (27/27)
./build_tests.sh

# Desktop Simulator (WSLg / Linux X11)
./build_sim.sh
./build-sim/vos_sim

# PicoCalc + Pimoroni Pico Plus 2 W (.uf2)
./build_picocalc.sh
# Flash build-picocalc/vos_picocalc.uf2 to RPI-RP2350
```

## Controls

| Input | Action |
| :--- | :--- |
| `F1` | Toggle Virtual Mouse **Cursor Mode** (`CUR`) / **Key Mode** (`KEY`) |
| `F2` | Open / close `[V OS]` Apps menu |
| `F5` / `F10` (`Shift+F5`) | Capture 320×320 24-bit BMP screenshot to `/Images/` (also Desktop right-click → `Screenshot`) |
| `Arrows` (in `CUR` mode) | Move pointer (`Shift` + Arrows for fast move) |
| `Enter` / `Space` (in `CUR` mode) | Left click / Right click |
| `Alt + Tab` | Cycle open windows |
| `Alt + Enter` | Maximize / restore focused window |
| `Alt + Arrows` | Move focused window (`Shift+Alt+Arrows` for coarse move) |
| `Alt + Esc` | Close focused window |
| Mouse (BLE/Classic BT or Simulator) | Drag titlebars, click icons/buttons, scroll wheel, right-click desktop |

## Documentation

Full user documentation lives in [`docs/`](./docs/README.md):

- **Quick Starts:** [PicoCalc Hardware](./docs/quickstart/picocalc.md) | [Desktop Simulator](./docs/quickstart/simulator.md)
- **Learn:** [Learn V OS](./docs/learn/index.md) (Desktop, Windows, Taskbar, Cursor/Key Mode, Storage Root, Wireless, Programming)
- **Guides:** [Wi-Fi, NTP & FTP](./docs/guides/wifi-ntp-and-ftp.md) | [Bluetooth Mouse](./docs/guides/bluetooth-mouse.md) | [Screenshots & USB Logs](./docs/guides/screenshots-and-usb-logs.md) | [MicroPython & SD Libraries](./docs/guides/micropython-and-libraries.md) | [Native C & GUI Apps](./docs/guides/native-c-gui-apps.md)
- **Reference:** [Apps & Shortcuts](./docs/reference/apps-and-shortcuts.md) | [Terminal, Storage & `config.ini`](./docs/reference/terminal-and-config.md) | [MicroPython `vos` Module](./docs/reference/python-vos-module.md) | [Native C & UI API](./docs/reference/c-api-and-ui.md) | [VScript & Spreadsheet](./docs/reference/vscript-and-spreadsheet.md)
- **Architecture:** [GLOSSARY.md](./GLOSSARY.md) | [ADR-0001: Dual-Core Audio & Wireless Coexistence](./docs/adr/0001-dual-core-audio-and-wireless-coex.md) | [ADR-0002: PicoCalc Hardware Invariants](./docs/adr/0002-picocalc-hardware-invariants.md)
