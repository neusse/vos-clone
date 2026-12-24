# Native C Compiler & V OS UI API Reference

Complete Reference for the on-device native C compiler (`cc`), its V OS system/storage hooks, and its immediate-mode UI **Window** API (`#include <vos.h>`).

For concepts and walkthroughs, see [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c) and [Build Native C Console and GUI Apps on PicoCalc](../guides/native-c-gui-apps.md).

## Compiler Scope & Limits

- **RP2350 PicoCalc backend (`pshell-cc`):** Compiles a single-file C subset (`int`, `char`, `float`, pointers, arrays, `struct`, `union`, `enum`, `sizeof`, `for`/`while`/`do`/`switch`/`goto`, `#define` integer/float constants, `#ifdef`/`#ifndef`/`#endif`) natively to ARM Thumb-2 in a **32 KB executable internal SRAM arena** (16 KB code + 16 KB globals). `#include <...>` lines are accepted and ignored because all built-ins are pre-registered.
- **SDL2 Simulator backend (`gcc/dlopen`):** Compiles the same `.c` file via host `gcc -shared` with the identical `vos_*` hooks and constants.

## Standard C and Math Subset

Available directly without external linking:

- **I/O & Formatting:** `printf`, `sprintf`, `open`, `opendir`, `read`, `readdir`, `write`, `close`, `lseek`, `remove`, `rename` (backed by the **Storage Root**)
- **Memory & Strings:** `malloc`, `calloc`, `free`, `exit`, `atoi`, `rand`, `srand`, `strtol`, `strlen`, `strcmp`, `strncmp`, `strcpy`, `strncpy`, `strcat`, `strncat`, `strchr`, `strrchr`, `strdup`, `memcpy`, `memmove`, `memset`, `memcmp`
- **Hardware FPU Math & Time:** `sinf`, `cosf`, `tanf`, `asinf`, `acosf`, `atanf`, `atan2f`, `sqrtf` (inline RP2350 `vsqrt.f32`), `fabsf`, `floorf`, `fmodf`, `sleep_ms`

## Predefined Constants

- **RGB565 Colors:** `VOS_BLACK`, `VOS_WHITE`, `VOS_RED`, `VOS_GREEN`, `VOS_BLUE`, `VOS_YELLOW`, `VOS_CYAN`, `VOS_MAGENTA`, `VOS_GRAY`, `VOS_DARK`
- **Keys:** `VOS_KEY_UP`, `VOS_KEY_DOWN`, `VOS_KEY_LEFT`, `VOS_KEY_RIGHT`, `VOS_KEY_ENTER`, `VOS_KEY_ESC`, `VOS_KEY_BACKSPACE`, `VOS_KEY_TAB`
- **Booleans & File Flags:** `TRUE`, `true`, `FALSE`, `false`, `O_RDONLY`, `O_WRONLY`, `O_RDWR`, `O_CREAT`, `O_EXCL`, `O_TRUNC`, `O_APPEND`, `SEEK_SET`, `SEEK_CUR`, `SEEK_END`

---

## System, Audio, and Storage Hooks

### `vos_millis`
```c
int vos_millis(void);
```
Returns system uptime in milliseconds.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos_sleep`
```c
void vos_sleep(int ms);
```
Sleeps for `ms` milliseconds while polling background V OS services (SD hotplug, Wi-Fi/NTP, FTP, Timer) and checking for `Ctrl+C` abort and `F5`/`F10` screenshots.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos_beep`
```c
void vos_beep(int freq_hz, int ms);
```
Plays a tone at `freq_hz` for `ms` milliseconds (clamped to `2000`).
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos_battery`
```c
int vos_battery(void);
```
Returns the **Southbridge** battery charge percentage (`0..100`, or `-1` if unavailable).
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos_wifi_ok`
```c
int vos_wifi_ok(void);
```
Returns `1` if Wi-Fi STA is connected, `0` otherwise.
Concept: [Wireless: Wi-Fi, Auto-NTP RTC, and FTP Server](../learn/index.md#wireless-wi-fi-auto-ntp-rtc-and-ftp-server).

### `vos_rand`
```c
int vos_rand(void);
```
Returns a non-negative 31-bit pseudo-random integer.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos_read_file`
```c
int vos_read_file(const char *path, char *buf, int max_len);
```
Reads up to `max_len - 1` bytes from `path` in the **Storage Root**, null-terminates `buf`, and returns bytes read (or `-1` on error).
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos_write_file`
```c
int vos_write_file(const char *path, const char *buf, int len);
```
Creates or truncates `path` in the **Storage Root**, writes `len` bytes from `buf`, and returns bytes written (or `-1` on error).
Concept: [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

### `vos_screenshot`
```c
int vos_screenshot(void);
```
Captures the current 320×320 framebuffer to `/Images/` as a 24-bit BMP. Returns `1` on success, `0` on failure.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

---

## Interactive UI Window & Graphics Hooks

All drawing coordinates `(x, y)` are relative to the open C-App **Window** client area `(0, 0)`..`(vos_win_w()-1, vos_win_h()-1)` and clipped automatically.

### `vos_ui_open`
```c
int vos_ui_open(const char *title, int w, int h);
```
Opens a centered, draggable V OS **Window** (`w` clamped `100..312`, `h` clamped `80..290`) with title bar and `[x]` close button. Returns `1`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_ui_close`
```c
void vos_ui_close(void);
```
Closes the C-App **Window** and redraws the underlying **Desktop** and **Terminal**. Also called automatically when `main()` returns or calls `exit()`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_ui_running`
```c
int vos_ui_running(void);
```
Pumps V OS events, handles window dragging, `[x]` close clicks, `Esc`/`Ctrl+C` exit, and `F5`/`F10` screenshots. Returns `1` while the **Window** remains open and `0` once closed.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_ui_present`
```c
void vos_ui_present(void);
```
Refreshes the window frame, composites the pointer cursor (saving and restoring underlying canvas pixels so persistent canvases never smear), and pushes the framebuffer to the LCD.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_win_w`
```c
int vos_win_w(void);
```
Returns the client area width in pixels.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_win_h`
```c
int vos_win_h(void);
```
Returns the client area height in pixels.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_rgb`
```c
int vos_rgb(int r, int g, int b);
```
Converts 8-bit `r`, `g`, `b` (`0..255`) into a 16-bit RGB565 color value.
Concept: [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

### `vos_clear`
```c
void vos_clear(int color);
```
Fills the **Window** client area with RGB565 `color`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_pixel`
```c
void vos_pixel(int x, int y, int color);
```
Sets a single pixel at `(x, y)` to RGB565 `color`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_line`
```c
void vos_line(int x0, int y0, int x1, int y1, int color);
```
Draws a 1-pixel line from `(x0, y0)` to `(x1, y1)`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_rect`
```c
void vos_rect(int x, int y, int w, int h, int color);
```
Draws an unfilled rectangle outline.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_fill_rect`
```c
void vos_fill_rect(int x, int y, int w, int h, int color);
```
Draws a solid filled rectangle.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_circle`
```c
void vos_circle(int cx, int cy, int r, int color);
```
Draws an unfilled midpoint circle centered at `(cx, cy)` with radius `r`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_fill_circle`
```c
void vos_fill_circle(int cx, int cy, int r, int color);
```
Draws a solid filled circle centered at `(cx, cy)` with radius `r`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_text`
```c
void vos_text(int x, int y, const char *s, int color);
```
Renders string `s` using the V OS 6×8 bitmap font at `(x, y)`.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_panel`
```c
void vos_panel(int x, int y, int w, int h, int sunken);
```
Draws a themed V OS 3D beveled panel (`sunken = 0` for raised panel, `sunken = 1` for recessed field background).
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_button`
```c
int vos_button(int x, int y, int w, int h, const char *label);
```
Draws a themed V OS 3D button with hover and press states. Returns `1` on the frame the user clicks inside it, `0` otherwise.
Concept: [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar).

### `vos_mouse_x`
```c
int vos_mouse_x(void);
```
Returns pointer X coordinate relative to the client area.
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos_mouse_y`
```c
int vos_mouse_y(void);
```
Returns pointer Y coordinate relative to the client area.
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos_mouse_down`
```c
int vos_mouse_down(void);
```
Returns `1` while the primary mouse button is held down, `0` otherwise.
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos_mouse_clicked`
```c
int vos_mouse_clicked(void);
```
Returns `1` on the frame a left mouse press occurred inside the client area, `0` otherwise.
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

### `vos_key`
```c
int vos_key(void);
```
Consumes and returns the last key code pressed (ASCII `32..126` or `VOS_KEY_*`), or `0` if no key is pending.
Concept: [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).
