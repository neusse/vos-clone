# Learn V OS

This guide walks through every core concept of **V OS Clone** in dependency order. Each section explains the problem it solves, introduces the concept by its canonical name from [GLOSSARY.md](../../GLOSSARY.md), and links to the [Reference](../reference/apps-and-shortcuts.md) entries for exact details.

---

## Why V OS on PicoCalc

Most handheld microcontroller environments give you either a single full-screen REPL or a reboot-to-switch launcher. When you want to edit a file, check battery or Wi-Fi status, run a calculation, and test a script side by side, you end up swapping SD cards or reflashing firmware.

V OS turns the ClockworkPi PicoCalc (with a Pimoroni Pico Plus 2 W) into a self-contained retro-modern multitasking desktop:

- A 320×320 windowing **Desktop** with 14 built-in **Apps** running concurrently in RAM.
- Three on-device programming runtimes — **VScript**, MicroPython 1.24, and a native ARM Thumb-2 C compiler (`cc`) — with no PC required.
- Built-in Wi-Fi, automatic NTP clock sync, passive FTP file transfer, Bluetooth HID mouse support, and one-key BMP screenshots.

---

## Desktop, Windows, and Taskbar

A 320×320 screen is compact. Running multiple tools without visual chaos requires a predictable layout for launching, switching, and closing programs.

- **Desktop**: The 320×320 root workspace holding shortcut icons, open **Windows**, right-click menus, and the **Taskbar**. Right-clicking empty Desktop space opens a quick menu (`Next Theme`, `New Text Pad`, `Screenshot`, `System Info`).
- **Window**: A movable, z-ordered frame hosting one running **App**. Every **Window** has an active/inactive title bar, a maximize/restore button (`[□]` or `Alt+Enter`), a close button (`[x]` or `Alt+Esc`), and a clipped client area. Dragging the title bar moves the **Window**; `Alt+Arrows` moves it from the keyboard.
- **Taskbar**: The 22-pixel bar along the bottom edge showing:
  - `[V OS]` menu button (`F2`) with categorized submenus (`Utilities`, `Games`, `Media`, `System`)
  - Tabs for open **Windows** (click or press `Alt+Tab` to focus)
  - Live status badges: Wi-Fi (`WF`), active countdown timer badge, input mode (`CUR`/`KEY`), local clock (`HH:MM`), and **Southbridge** battery indicator

See [Built-in Apps, Controls, and Shortcuts](../reference/apps-and-shortcuts.md) for the complete list of **Apps** and hotkeys.

---

## Cursor Mode, Key Mode, and Bluetooth Mouse

The PicoCalc has a physical thumb keyboard and directional arrows, but no built-in trackball or touchscreen. Navigating buttons, menus, and draggable **Windows** while still typing cleanly into editors and terminals requires separating pointer movement from text entry.

- **Southbridge**: The PicoCalc's STM32F103 co-processor that scans the physical keyboard, reads battery charge state, and drives LCD/keyboard backlight brightness over I2C1.
- **Cursor Mode** (`CUR`): Pressing `F1` switches arrow keys to steer the on-screen pointer (`Shift+Arrows` for fast movement). `Enter` synthesizes left click and `Space` synthesizes right click.
- **Key Mode** (`KEY`): Pressing `F1` again routes all physical keys directly to the focused **Window** for typing, REPL entry, and arcade game controls.
- **Bluetooth Mouse**: Pair any BLE HOGP or Classic Bluetooth HID mouse in [Settings](../reference/apps-and-shortcuts.md#settings). Once bonded, the mouse reconnects automatically in the background; if the mouse sleeps or disconnects, V OS switches back to **Cursor Mode** so you are never stranded.

<details>
<summary>Aside: How F1 interacts with a Bluetooth mouse</summary>

When a Bluetooth mouse is connected, moving it updates the pointer immediately even while the keyboard stays in **Key Mode**. That lets you type continuously in **Terminal** or **Text Pad** while pointing and clicking with your physical mouse.

</details>

Follow [Pair and Use a Bluetooth Mouse](../guides/bluetooth-mouse.md) for pairing steps.

---

## Storage Root and Settings

Files created on the PicoCalc must survive reboots and stay portable between hardware and the SDL2 simulator without risking path escapes or OS-specific drive letters.

- **Storage Root**: The unified `/` directory namespace backed by the PicoCalc MicroSD card (FatFs with long filenames and real timestamps) or `./sim-sd` in the simulator. On mount, V OS ensures a standard folder layout (`/Apps`, `/C`, `/Python`, `/Python/lib`, `/Notes`, `/Sheets`, `/Draw`, `/Images`, `/Music`, `/System`).
- **Settings** & `config.ini`: Theme (`Retro Grey`, `Modern Dark`, `Ocean Blue`, `Amber CRT`), backlight level, sound mute, startup mode, Wi-Fi credentials, timezone offset, 12h/24h clock, NTP server, and USB serial debug logging are persisted in `/System/config.ini`.

See [Terminal Commands, Storage Root, and `config.ini`](../reference/terminal-and-config.md) for every folder and configuration key.

---

## Wireless: Wi-Fi, Auto-NTP RTC, and FTP Server

Pulling the MicroSD card every time you want to copy a screenshot or upload a script slows down tinkering, and the RP2350 resets its clock on cold boot without a battery-backed external RTC.

- **Wi-Fi STA**: Configure your SSID and password once in `Settings → WiFi/NTP`. V OS joins automatically after boot (deferring Bluetooth reconnect briefly so Wi-Fi association gets clean radio airtime).
- **Auto-NTP RTC**: Once Wi-Fi obtains an IP address, V OS queries your configured NTP server (`pool.ntp.org` with automatic fallback to `162.159.200.1`) and sets the RP2350 hardware Always-On (AON) Timer. The **Taskbar** clock, MicroPython [`vos.time()`](../reference/python-vos-module.md#vostime), and FatFs file timestamps all use this clock.
- **FTP Server**: Opening [FTP Server](../reference/apps-and-shortcuts.md#ftp-server) starts a passive-mode (`PASV`) FTP server on port `21` (port `2121` in simulator). Because the CYW43439 shares one 2.4 GHz radio between Wi-Fi and Bluetooth, starting FTP automatically pauses Bluetooth scanning/connections and disables Wi-Fi power-save (`CYW43_NONE_PM`) for full transfer speed, then resumes Bluetooth when you close the **Window**.

Follow [Connect Wi-Fi, Sync NTP Clock, and Transfer Files via FTP](../guides/wifi-ntp-and-ftp.md) for step-by-step setup with WinSCP.

---

## On-Device Programming: VScript, MicroPython, and Native C

Different handheld tasks call for different trade-offs between safety, speed, and convenience. V OS includes three built-in runtimes so you can pick the right tool right on the PicoCalc:

| Runtime | File Extension | Where it runs | Best for | Safety |
| :--- | :--- | :--- | :--- | :--- |
| **VScript** | `.vs` in `/Apps/` | Cooperative bytecode VM in PSRAM | Quick Volos-compatible GUI widgets & canvas apps | Sandboxed, instant Stop |
| **MicroPython 1.24** | `.py` in `/Python/` | 1 MB heap in QMI PSRAM inside **Terminal** | Interactive REPL, math/JSON/regex, automation, SD libraries | `Ctrl+C` + 8 s watchdog |
| **Native C (`cc`)** | `.c` in `/C/` | 150 MHz ARM Thumb-2 in 32 KB internal SRAM | Maximum CPU speed, hardware FPU floats, custom C GUI windows | Native CPU (no sandbox) |

- **VScript**: A line-oriented language compatible with Volos Projects' `.vs` apps. Edit and run inside the **VScript** **App** or click any `.vs` file in **Files**. See [VScript & Spreadsheet Reference](../reference/vscript-and-spreadsheet.md).
- **MicroPython 1.24**: Runs inside **Terminal** (`>>>` REPL or `run file.py`) with `import vos` for hardware and Storage Root access plus full `import` support for `.py` libraries placed in `/Python/lib/`. See [MicroPython `vos` Module Reference](../reference/python-vos-module.md).
- **Native C (`cc`)**: Adapted from `lurk101/pshell` (the same compiler core used by `picocalc-cc`). Compiles `.c` files on-device straight into executable SRAM with zero reboot and exposes V OS system, file, audio, and immediate-mode GUI window hooks (`vos_ui_open`, `vos_button`, `vos_fill_circle`). On the SDL2 simulator, `cc` compiles the exact same `.c` files via host `gcc` + `dlopen`. See [Native C Compiler & V OS UI API Reference](../reference/c-api-and-ui.md).

<details>
<summary>Aside: Native C safety vs MicroPython & VScript</summary>

Because `cc` emits real ARM Thumb-2 machine instructions and executes them directly on Core 0, an infinite loop without `vos_sleep()` / `vos_ui_running()` or a dereference of an invalid pointer can freeze the PicoCalc until you cycle power. Use MicroPython or **VScript** when experimenting interactively, and save your `.c` file to the **Storage Root** before running it.

</details>

Next, pick a task from the [User Guides](./index.md) or browse the [Guides index](../README.md#guides).
