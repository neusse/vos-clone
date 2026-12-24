# Quick Start: Desktop Simulator

Build and run the SDL2 desktop simulator (`vos_sim`) on WSL2 or Linux to test V OS **Apps**, MicroPython scripts, **VScript**, and native C GUI programs without touching hardware.

## Prerequisites

- Linux or Windows 11 with WSL2 (WSLg enabled)
- `cmake`, `gcc`, `pkg-config`, and `libsdl2-dev`

On Ubuntu / Debian / WSL2:

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsdl2-dev
```

## 1. Run the host unit tests

```bash
./build_tests.sh
```

All 27 tests across five suites (`vos_tests`, `vos_vscript_tests`, `vos_sheet_tests`, `vos_python_tests`, `vos_cc_tests`) execute and report `passed`.

## 2. Build and launch the simulator

```bash
./build_sim.sh
DISPLAY=:0 ./build-sim/vos_sim
```

The simulator opens a 640×640 window (2× integer scale of the 320×320 PicoCalc screen) backed by a local `./sim-sd` [Storage Root](../learn/index.md#storage-root-and-settings).

## 3. Run a MicroPython or C demo inside Terminal

1. Click `[V OS]` on the [Taskbar](../learn/index.md#desktop-windows-and-taskbar) (or press `F2`) and open **Terminal**.
2. Try MicroPython right at the `>>>` prompt:

```python
import vos
vos.battery()
```

3. Switch to the shell and run the native C UI demo:

```text
shell
ccdemo
cc ui_demo.c
```

## Next steps

- Read [Learn V OS](../learn/index.md) for the complete mental model.
- See [Built-in Apps, Controls, and Shortcuts](../reference/apps-and-shortcuts.md) for every keyboard shortcut and **App**.
