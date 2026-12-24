# Write MicroPython Scripts and Add SD Card Libraries

Run interactive MicroPython 1.24.1 code on V OS, access hardware through `import vos`, and install external pure-Python `.py` modules on your MicroSD card.

**Assumes:** [Storage Root and Settings](../learn/index.md#storage-root-and-settings), [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c).

## 1. Use the interactive REPL

Open [Terminal](../reference/apps-and-shortcuts.md#terminal) (`[V OS] → Utilities → Terminal`). It launches directly at the `>>>` MicroPython prompt with a 1 MB heap in QMI PSRAM:

```python
import math, vos
print("Battery:", vos.battery())
print("Wi-Fi:", vos.wifi())
vos.beep(880, 40)
```

Multi-line blocks (`def`, `for`, `if`, `class`) automatically switch to `... ` continuation prompts; press `Enter` on an empty line to execute. Press `Ctrl+C` to interrupt long loops (an 8-second watchdog also protects against runaway code).

List every built-in module right inside the REPL:

```python
help("modules")
```

## 2. Create and run a `.py` script

Switch to shell mode (`shell`) and generate the starter script:

```text
demo
run hello.py
```

Or open any `.py` file in **Text Pad** (`edit /Python/myscript.py`) and run it by clicking the file in [Files](../reference/apps-and-shortcuts.md#files) or running `run myscript.py` in **Terminal**.

## 3. Install external `.py` libraries on SD

Because V OS does not bundle `pip`, add external pure-Python modules by copying `.py` files or package directories into `/Python/lib/` on the [Storage Root](../learn/index.md#storage-root-and-settings) (either via SD card reader or [FTP Server](./wifi-ntp-and-ftp.md)):

1. Place single-file modules at `/Python/lib/mymod.py` (or packages at `/Python/lib/mypkg/__init__.py`).
2. `sys.path` is pre-configured with `['/Python', '/Python/lib', '/']`.
3. Import directly in the REPL or any script:

```python
import mymod
```

## Complete example: logger using `vos` and `json`

Save as `/Python/log_status.py` and run with `run log_status.py`:

```python
import json
import vos

pct, charging = vos.battery()
wifi_ok, wifi_txt = vos.wifi()
entry = {
    "time": vos.time(),
    "battery_pct": pct,
    "charging": charging,
    "wifi": wifi_txt,
    "uptime_ms": vos.millis(),
}
vos.write("/Notes/status.json", json.dumps(entry))
print("Saved:", vos.read("/Notes/status.json"))
vos.beep(1046, 30)
```

See [MicroPython `vos` Module Reference](../reference/python-vos-module.md) for every [`vos.battery`](../reference/python-vos-module.md#vosbattery), [`vos.wifi`](../reference/python-vos-module.md#voswifi), [`vos.read`](../reference/python-vos-module.md#vosread), [`vos.write`](../reference/python-vos-module.md#voswrite), and [`vos.beep`](../reference/python-vos-module.md#vosbeep) signature.
