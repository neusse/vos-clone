# Build Native C Console and GUI Apps on PicoCalc

Write, compile, and run native C programs directly on the PicoCalc (150 MHz RP2350 ARM Thumb-2) or in the SDL2 simulator — including movable V OS GUI **Windows** with 2D graphics and clickable 3D buttons.

**Assumes:** [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar), [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

## 1. Generate and run the built-in C demos

Open [Terminal](../reference/apps-and-shortcuts.md#terminal), switch to shell mode (`shell`), and run:

```text
ccdemo
cc hello.c
cc ui_demo.c
```

- `/C/hello.c` runs in the console using hardware FPU [`sqrtf`](../reference/c-api-and-ui.md#standard-c-and-math-subset), [`vos_battery`](../reference/c-api-and-ui.md#vos_battery), [`vos_wifi_ok`](../reference/c-api-and-ui.md#vos_wifi_ok), and [`vos_beep`](../reference/c-api-and-ui.md#vos_beep).
- `/C/ui_demo.c` opens a live V OS **Window** with a bouncing ball and interactive `+1`, `Beep`, and `Reset` buttons.

You can also click any `.c` file directly in [Files](../reference/apps-and-shortcuts.md#files) to compile and launch it.

## 2. Write a C console app with SD storage

Save as `/C/notes_count.c` using **Text Pad** (`edit /C/notes_count.c`) or upload via [FTP Server](./wifi-ntp-and-ftp.md):

```c
#include <stdio.h>
#include <string.h>
#include <vos.h>

int main() {
    char buf[128];
    const char *msg = "Compiled natively on PicoCalc!\n";
    vos_write_file("/Notes/from_c.txt", msg, strlen(msg));
    int n = vos_read_file("/Notes/from_c.txt", buf, 128);
    printf("Read %d bytes: %s", n, buf);
    vos_beep(880, 30);
    return n;
}
```

Run it with `cc notes_count.c`. Terminal prints the `printf` output followed by `CC = <return value>`.

## 3. Build an interactive GUI app in C

Use the immediate-mode UI loop:

1. Call [`vos_ui_open`](../reference/c-api-and-ui.md#vos_ui_open) to open a centered, draggable V OS **Window**.
2. Loop while [`vos_ui_running`](../reference/c-api-and-ui.md#vos_ui_running) returns `1` (this handles `[x]` close, `Esc`/`Ctrl+C`, title-bar dragging, `F5` screenshots, and background Wi-Fi/FTP).
3. Draw with [`vos_clear`](../reference/c-api-and-ui.md#vos_clear), [`vos_panel`](../reference/c-api-and-ui.md#vos_panel), [`vos_fill_circle`](../reference/c-api-and-ui.md#vos_fill_circle), [`vos_text`](../reference/c-api-and-ui.md#vos_text), and clickable [`vos_button`](../reference/c-api-and-ui.md#vos_button).
4. Call [`vos_ui_present`](../reference/c-api-and-ui.md#vos_ui_present) and [`vos_sleep`](../reference/c-api-and-ui.md#vos_sleep) each frame.
5. Call [`vos_ui_close`](../reference/c-api-and-ui.md#vos_ui_close) before returning.

## Complete example: interactive C Counter App

Save as `/C/counter.c` and run `cc counter.c`:

```c
#include <stdio.h>
#include <vos.h>

int main() {
    int count = 0;
    char buf[32];
    vos_ui_open("C Counter", 200, 140);
    while (vos_ui_running()) {
        int w = vos_win_w();
        vos_clear(vos_rgb(20, 32, 48));
        vos_panel(8, 8, w - 16, 44, 1);
        sprintf(buf, "Count: %d", count);
        vos_text(18, 24, buf, VOS_YELLOW);
        if (vos_button(8, 62, 84, 24, "+1")) {
            count++;
            vos_beep(880, 18);
        }
        if (vos_button(100, 62, 84, 24, "Reset")) {
            count = 0;
            vos_beep(440, 20);
        }
        vos_ui_present();
        vos_sleep(16);
    }
    vos_ui_close();
    return count;
}
```

See [Native C Compiler & V OS UI API Reference](../reference/c-api-and-ui.md) for every function signature, predefined color/key constant, and language subset limit.
