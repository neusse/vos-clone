# V OS Clone (PicoCalc)

A C work-alike of Volos Projects' V OS built for the ClockworkPi PicoCalc (Pimoroni Pico Plus 2 W) alongside a matching SDL2 desktop simulator.

## Language

### Hardware & Input

**Southbridge**:
The PicoCalc's STM32F103 co-processor responsible for physical key scanning, display/keyboard backlight brightness, and battery telemetry.
_Avoid_: keyboard MCU, PMU controller, matrix chip

**Cursor Mode**:
The input mode (`CUR`) in which the PicoCalc's physical arrow keys steer the on-screen pointer and Enter/Space synthesize left/right clicks.
_Avoid_: mouse emulation mode, virtual mouse

**Key Mode**:
The input mode (`KEY`) in which physical keys go directly to the focused window for typing and app shortcuts.
_Avoid_: typing mode, normal mode

### Desktop & Apps

**Desktop**:
The root 320×320 workspace holding app shortcut icons, open **Windows**, the **Taskbar**, and pop-up menus.
_Avoid_: home screen, launcher

**Window**:
A movable, z-ordered frame hosting one running **App** with a title bar, close button, and clipped client area.
_Avoid_: panel, view, dialog

**Taskbar**:
The persistent bar along the bottom edge showing the Apps button, open **Window** tabs, the **Cursor Mode** / **Key Mode** toggle, battery status, and clock.
_Avoid_: status bar, dock, bottom bar

**App**:
A built-in C program, user-authored **VScript** program, or native C program rendered inside a **Window** on the **Desktop**.
_Avoid_: applet, widget, module

### Storage & Scripting

**Storage Root**:
The top-level `/` directory namespace backed by the PicoCalc MicroSD card (or the simulator's local root folder), containing `/Apps`, `/C`, `/Python`, `/Python/lib`, `/Notes`, `/Sheets`, `/Draw`, `/Images`, `/Music`, and `/System`.
_Avoid_: SD root, data dir, filesystem root

**VScript**:
A plain-text `.vs` program written in Volos Projects' line-oriented scripting language, stored under `/Apps` in the **Storage Root** and executed inside a **Window**.
_Avoid_: script, macro, BASIC script
