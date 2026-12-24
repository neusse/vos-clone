# MicroPython `vos` Module Reference

Complete Reference for every public export in the built-in `vos` MicroPython module (`import vos`), plus the enabled standard library modules.

For concepts and workflow, see [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c) and [Write MicroPython Scripts and Add SD Card Libraries](../guides/micropython-and-libraries.md).

## Built-in Python Modules

MicroPython 1.24.1 runs with a 1 MB heap in QMI PSRAM (64 KB SRAM fallback), double-precision floats, f-strings, comprehensions, classes, generators, `sys.path = ['/Python', '/Python/lib', '/']`, `Ctrl+C` interrupts, and an 8-second execution watchdog.

Enabled built-in modules (`help("modules")`): `vos`, `sys`, `gc`, `math`, `json`, `random`, `re`, `binascii`, `hashlib` (`sha256`), `heapq`, `collections`, `struct`, `array`, `io`.

---

## `vos` Module Exports

### `vos.beep`
```python
vos.beep(freq_hz: int, duration_ms: int = 50) -> None
```
Plays a square-wave tone on the PicoCalc speakers. `duration_ms` is clamped to `0..2000`.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos.millis`
```python
vos.millis() -> int
```
Returns system uptime in milliseconds since boot.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos.sleep_ms`
```python
vos.sleep_ms(ms: int) -> None
```
Pauses execution for `ms` milliseconds (clamped to `0..10000`) while yielding cooperatively and checking for `Ctrl+C` (`KeyboardInterrupt`).
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos.time`
```python
vos.time() -> tuple[int, int, int, int, int, int] | None
```
Returns local RTC time as `(year, month, day, hour, min, sec)` once NTP has synchronized, or `None` if the clock is not yet synced.
Concept: [Wireless: Wi-Fi, Auto-NTP RTC, and FTP Server](../learn/index.md#wireless-wi-fi-auto-ntp-rtc-and-ftp-server).

### `vos.battery`
```python
vos.battery() -> tuple[int, bool]
```
Returns `(percent, charging)` read from the **Southbridge** (`percent` is `0..100`, or `-1` if unknown).
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos.wifi`
```python
vos.wifi() -> tuple[bool, str]
```
Returns `(connected, status_or_ip)` describing the current Wi-Fi STA link.
Concept: [Wireless: Wi-Fi, Auto-NTP RTC, and FTP Server](../learn/index.md#wireless-wi-fi-auto-ntp-rtc-and-ftp-server).

### `vos.ls`
```python
vos.ls(path: str = "/") -> list[str]
```
Lists entries in `path` inside the **Storage Root**. Directory names end with `/`. Raises `OSError` if `path` cannot be opened.
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.read`
```python
vos.read(path: str) -> str
```
Reads a file from the **Storage Root** and returns its contents as a string (maximum 64 KB). Raises `OSError` if not found or unreadable, and `ValueError` if larger than 64 KB.
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.write`
```python
vos.write(path: str, text: str) -> int
```
Creates or truncates `path` in the **Storage Root**, writes `text`, and returns the number of bytes written. Raises `OSError` on failure.
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.rm`
```python
vos.rm(path: str) -> None
```
Removes a file or empty directory in the **Storage Root**. Raises `OSError` on failure.
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.mkdir`
```python
vos.mkdir(path: str) -> None
```
Creates a directory in the **Storage Root**. Raises `OSError` on failure.
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.clear`
```python
vos.clear() -> None
```
Clears the **Terminal** output scrollback buffer.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos.theme`
```python
vos.theme(index: int) -> None
```
Switches the active **Desktop** theme (`0` = Retro Grey, `1` = Modern Dark, `2` = Ocean Blue, `3` = Amber CRT).
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos.open_app`
```python
vos.open_app(app_id: str) -> bool
```
Opens or focuses the built-in **App** matching `app_id` (for example `"sysinfo"`, `"files"`, `"ftp"`). Returns `True` if found, `False` otherwise.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).
