# Terminal Commands, Storage Root, and `config.ini`

Reference for [Terminal](../reference/apps-and-shortcuts.md#terminal) shell commands, the [Storage Root](../learn/index.md#storage-root-and-settings) directory layout, and `/System/config.ini` configuration keys.

## Terminal Shell Commands

**Terminal** opens in MicroPython `>>>` REPL mode. Type `shell` (or `exit()`) to switch to shell mode, and `python` (or `py`) to return to the REPL. See [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

| Command | Usage | What it does |
| :--- | :--- | :--- |
| `help` | `help` | Lists available shell commands. |
| `cc` | `cc <file.c> [args...]` | Compiles and executes a native C program (checks current directory, then `/C/`). With no arguments, prints the active compiler backend. |
| `ccdemo` | `ccdemo` | Writes starter C demos `/C/hello.c` and `/C/ui_demo.c`. |
| `python` / `py` | `python [file.py]` | Enters MicroPython `>>>` REPL, or runs `file.py` if a path is given. |
| `run` | `run <file.py>` | Runs a MicroPython script (checks current directory, then `/Python/`). |
| `demo` | `demo` | Writes starter MicroPython demo `/Python/hello.py`. |
| `ls` | `ls [path]` | Lists files and `[D]` directories in current or given path. |
| `cd` | `cd [path]` | Changes current working directory (defaults to `/`). |
| `pwd` | `pwd` | Prints current working directory. |
| `cat` | `cat <file>` | Prints up to 4 KB of a text file. |
| `edit` | `edit <file>` | Opens `<file>` in [Text Pad](./apps-and-shortcuts.md#text-pad). |
| `mkdir` | `mkdir <path>` | Creates a directory in the **Storage Root**. |
| `rm` | `rm <path>` | Deletes a file or empty directory. |
| `date` | `date` | Prints local RTC date/time and UTC offset if NTP has synced. |
| `wifi` | `wifi` | Prints current Wi-Fi status and IP address. |
| `ntp` | `ntp` | Triggers an immediate NTP time sync. |
| `shot` | `shot` | Captures a 24-bit BMP screenshot to `/Images/`. |
| `ftp` | `ftp [start\|stop]` | Starts, stops, or reports status of the Wi-Fi FTP server. |
| `log` | `log [on\|off]` | Enables, disables, or reports status of USB serial debug logging. |
| `free` | `free` | Prints total QMI PSRAM and MicroPython heap free/total bytes. |
| `open` | `open <app_id>` | Opens a built-in **App** by ID (see [Built-in Apps](./apps-and-shortcuts.md#built-in-apps)). |
| `clear` / `cls` | `clear` | Clears the **Terminal** output buffer. |

---

## Storage Root Layout

On mount, V OS guarantees these directories exist under `/` (MicroSD on PicoCalc, `./sim-sd` on simulator). See [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

| Path | Contents |
| :--- | :--- |
| `/Apps` | **VScript** (`.vs`) user apps |
| `/C` | Native C (`.c`) source files compiled by `cc` |
| `/Python` | MicroPython (`.py`) scripts (on `sys.path`) |
| `/Python/lib` | External pure-Python `.py` libraries and packages (on `sys.path`) |
| `/Notes` | Plain-text files created in **Text Pad** |
| `/Sheets` | **Spreadsheet** (`.sh`) files |
| `/Draw` | Drawing files |
| `/Images` | 24-bit BMP screenshots (`shot_YYYYMMDD_HHMMSS.bmp` or `shot_0001.bmp`) |
| `/Music` | Audio files |
| `/System` | Persistent configuration (`/System/config.ini`) and atomic FTP staging file |

---

## `/System/config.ini`

Plain `key=value` file loaded at boot and saved by [Settings](./apps-and-shortcuts.md#settings). Lines starting with `#` or `;` are comments. See [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `theme`
- **Type / Range:** Integer `0`–`3` (default `0`).
- **Values:** `0` = Retro Grey, `1` = Modern Dark, `2` = Ocean Blue, `3` = Amber CRT.

### `backlight`
- **Type / Range:** Integer `20`–`255` (default `200`).
- **Behavior:** **Southbridge** LCD backlight brightness level applied at boot.

### `sound`
- **Type / Range:** `0` or `1` (default `1`).
- **Behavior:** Enables (`1`) or mutes (`0`) PWM speaker beeps and chimes.

### `cursor_mode`
- **Type / Range:** `0` or `1` (default `1`).
- **Behavior:** Initial input mode at boot (`1` = [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse), `0` = [Key Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse)).

### `startup_app`
- **Type / Range:** String, up to 63 chars (default empty).
- **Behavior:** Optional app ID reserved for startup launch configuration.

### `wifi_ssid`
- **Type / Range:** String, up to 63 chars (default empty).
- **Behavior:** Saved 2.4 GHz Wi-Fi SSID joined automatically after boot.

### `wifi_pass`
- **Type / Range:** String, up to 63 chars (default empty).
- **Behavior:** Saved WPA2 passphrase for `wifi_ssid`.

### `tz_offset`
- **Type / Range:** Integer `-12` to `+14` (default `0`).
- **Behavior:** Local timezone offset in hours from UTC applied to NTP time.

### `clock_24h`
- **Type / Range:** `0` or `1` (default `1`).
- **Behavior:** **Taskbar** clock display format (`1` = 24-hour, `0` = 12-hour).

### `usb_log`
- **Type / Range:** `0` or `1` (default `1`).
- **Behavior:** Enables (`1`) or disables (`0`) event-only USB serial debug logs. See [Screenshots & USB Logs Guide](../guides/screenshots-and-usb-logs.md).

### `ntp_server`
- **Type / Range:** Hostname or IPv4 string, up to 63 chars (default `pool.ntp.org`).
- **Behavior:** Primary NTP server queried after Wi-Fi connects (automatically falls back to `162.159.200.1` if DNS fails).
