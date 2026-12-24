# Built-in Apps, Controls, and Shortcuts

Reference for all 14 built-in **Apps** registered on the [Desktop](../learn/index.md#desktop-windows-and-taskbar) and global keyboard/mouse controls.

## Global Controls & Shortcuts

| Input | Action | Concept |
| :--- | :--- | :--- |
| `F1` | Toggle [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`CUR`) / [Key Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`KEY`) | Input Modes |
| `F2` | Open or close `[V OS]` categorized Apps menu | [Taskbar](../learn/index.md#desktop-windows-and-taskbar) |
| `F5` or `F10` (`Shift+F5`) | Capture 320×320 24-bit BMP screenshot to `/Images/` | [Screenshots Guide](../guides/screenshots-and-usb-logs.md) |
| `Arrows` (in `CUR`) | Move pointer (`Shift+Arrows` for fast move) | [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) |
| `Enter` / `Space` (in `CUR`) | Left click / Right click | [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) |
| `Alt + Tab` | Focus next open **Window** | [Window](../learn/index.md#desktop-windows-and-taskbar) |
| `Alt + Enter` | Maximize or restore focused **Window** | [Window](../learn/index.md#desktop-windows-and-taskbar) |
| `Alt + Arrows` | Move focused **Window** (`Shift+Alt+Arrows` coarse step) | [Window](../learn/index.md#desktop-windows-and-taskbar) |
| `Alt + Esc` | Close focused **Window** | [Window](../learn/index.md#desktop-windows-and-taskbar) |
| Right-click empty **Desktop** | Open Desktop menu (`Next Theme`, `New Text Pad`, `Screenshot`, `System Info`) | [Desktop](../learn/index.md#desktop-windows-and-taskbar) |

---

## Built-in Apps

App IDs shown in parentheses can be launched from **Terminal** with `open <id>` or from MicroPython with [`vos.open_app(id)`](./python-vos-module.md#vosopen_app).

### Utilities

#### Files
- **App ID:** `files`
- **Purpose:** Browse, open, and delete files in the [Storage Root](../learn/index.md#storage-root-and-settings).
- **Click actions:** Opens `.vs` in **VScript**, `.sh` in **Spreadsheet**, `.py` in **Terminal** (MicroPython), `.c` in **Terminal** (native `cc`), and all other files in **Text Pad**.

#### Text Pad
- **App ID:** `notepad`
- **Purpose:** Plain-text editor with scrollback and shared `Open` / `Save As` modals for notes, `.py`, `.c`, and `.vs` files.

#### Spreadsheet
- **App ID:** `sheet`
- **Purpose:** Interactive formula grid (`.sh` files in `/Sheets/`). See [Spreadsheet Formula Reference](./vscript-and-spreadsheet.md#spreadsheet-sh-formulas).

#### Calculator
- **App ID:** `calc`
- **Purpose:** Four-function floating-point calculator with keyboard and pointer input.

#### Timer
- **App ID:** `timer`
- **Purpose:** Stopwatch (with 5 lap slots) and background Countdown timer that displays a live badge on the [Taskbar](../learn/index.md#desktop-windows-and-taskbar) and chimes on completion.

#### Terminal
- **App ID:** `terminal`
- **Purpose:** Interactive **MicroPython 1.24.1** `>>>` REPL, shell command prompt, and **on-device native C compiler (`cc`)**. See [Terminal Commands](./terminal-and-config.md#terminal-shell-commands).

#### FTP Server
- **App ID:** `ftp`
- **Purpose:** Built-in passive-mode (`PASV`) Wi-Fi FTP server (`port 21` on PicoCalc, `port 2121` on simulator). Auto-starts on open, pauses Bluetooth and Wi-Fi sleep for maximum throughput, and stops cleanly on close. See [Wi-Fi & FTP Guide](../guides/wifi-ntp-and-ftp.md).

#### VScript
- **App ID:** `vscript`
- **Purpose:** Editor and cooperative bytecode VM for Volos-compatible `.vs` programs in `/Apps/`. See [VScript Reference](./vscript-and-spreadsheet.md#vscript-vs-language).

### Games

#### Minesweeper
- **App ID:** `mines`
- **Purpose:** Classic minefield puzzle with left-click reveal and right-click flag.

#### Breakout
- **App ID:** `breakout`
- **Purpose:** Arcade brick-breaker with paddle control via mouse or keyboard arrows.

#### Comets
- **App ID:** `comets`
- **Purpose:** Vector-style space shooter with rotating ship, thrust, and splitting asteroids.

#### Pinball
- **App ID:** `pinball`
- **Purpose:** Arcade pinball table with left/right flippers, bumpers, plunger, and score counter.

### System

#### System Info
- **App ID:** `sysinfo`
- **Purpose:** Live hardware dashboard showing MCU/platform, QMI PSRAM size, SD mount status, Wi-Fi IP/state, NTP RTC time, **Southbridge** battery percent/charging, and backlight controls.

#### Settings
- **App ID:** `settings`
- **Purpose:** Tabbed configuration **App** (`General`, `Themes`, `WiFi/NTP`, `BT Mouse`) backed by [`/System/config.ini`](./terminal-and-config.md#systemconfigini) and BTstack Flash TLV bonds.
