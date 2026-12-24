# V OS Clone Documentation

Complete user documentation for **V OS Clone** on the ClockworkPi PicoCalc (Pimoroni Pico Plus 2 W) and the SDL2 desktop simulator.

## Quick Starts

Get running in minutes for your target mode:

- [Quick Start: PicoCalc Hardware](./quickstart/picocalc.md) — Flash `vos_picocalc.uf2`, insert your MicroSD card, and launch your first **App**.
- [Quick Start: Desktop Simulator](./quickstart/simulator.md) — Build and run `vos_sim` on WSL2 or Linux with the exact same GUI and runtimes.

## Learn

Start here for a concept-by-concept tour in reading order:

- [Learn V OS](./learn/index.md) — **Desktop**, **Windows**, **Taskbar**, **Cursor Mode** & **Key Mode**, **Storage Root**, wireless networking, and the three on-device programming runtimes (**VScript**, MicroPython, and native C).

## Guides

Step-by-step instructions for common tasks:

- [Connect Wi-Fi, Sync NTP Clock, and Transfer Files via FTP](./guides/wifi-ntp-and-ftp.md)
- [Pair and Use a Bluetooth Mouse](./guides/bluetooth-mouse.md)
- [Capture Screenshots and Read USB Serial Debug Logs](./guides/screenshots-and-usb-logs.md)
- [Write MicroPython Scripts and Add SD Card Libraries](./guides/micropython-and-libraries.md)
- [Build Native C Console and GUI Apps on PicoCalc](./guides/native-c-gui-apps.md)

## Reference

Hand-written, code-verified entries for every command, option, and API export:

- [Built-in Apps, Controls, and Shortcuts](./reference/apps-and-shortcuts.md)
- [Terminal Commands, Storage Root, and `config.ini`](./reference/terminal-and-config.md)
- [MicroPython `vos` Module Reference](./reference/python-vos-module.md)
- [Native C Compiler & V OS UI API Reference](./reference/c-api-and-ui.md)
- [VScript & Spreadsheet Formula Reference](./reference/vscript-and-spreadsheet.md)

## Architecture & Domain Docs

- [GLOSSARY.md](../GLOSSARY.md) — Canonical terms used throughout the docs and codebase.
- [ADR-0001: Dual-Core Audio & Wireless Coexistence](./adr/0001-dual-core-audio-and-wireless-coex.md)
- [ADR-0002: PicoCalc Hardware Invariants](./adr/0002-picocalc-hardware-invariants.md)
