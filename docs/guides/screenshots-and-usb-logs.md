# Capture Screenshots and Read USB Serial Debug Logs

Save lossless 320×320 24-bit BMP screenshots to your MicroSD card and inspect event-only USB serial diagnostics from your PC.

**Assumes:** [Desktop, Windows, and Taskbar](../learn/index.md#desktop-windows-and-taskbar), [Storage Root and Settings](../learn/index.md#storage-root-and-settings).

## 1. Capture a screenshot

Any of these four methods saves a 320×320 24-bit `.bmp` (~300 KB) to `/Images/`:

1. **Hotkey:** Press `F5` (or `F10` / `Shift+F5`). Works anywhere on the **Desktop**, over menus, and inside native C UI apps.
2. **Desktop menu:** Right-click empty **Desktop** space and choose **Screenshot** (the menu hides itself before capture).
3. **Terminal command:** Run [`shot`](../reference/terminal-and-config.md#terminal-shell-commands) in shell mode.
4. **Native C code:** Call [`vos_screenshot()`](../reference/c-api-and-ui.md#vos_screenshot).

When a screenshot succeeds:

- V OS plays a short 1480 Hz shutter chime.
- A 2-second toast banner displays the saved filename at the top of the screen (for example `Saved shot_20261224_120501.bmp`, or `shot_0001.bmp` if the RTC is not yet synced).

To copy screenshots to your PC without removing the SD card, follow [Connect Wi-Fi, Sync NTP Clock, and Transfer Files via FTP](./wifi-ntp-and-ftp.md).

## 2. Enable USB serial debug logging

Event-only logging is controlled by `usb_log` in [`/System/config.ini`](../reference/terminal-and-config.md#systemconfigini) (enabled by default). Toggle it anytime via:

- `Settings → General → USB Debug Log`, or
- **Terminal** shell command `log on` / `log off`.

## 3. Monitor logs from Windows PowerShell or Linux

Plug the PicoCalc into your PC via USB-C and identify its COM port (for example `COM4` on Windows or `/dev/ttyACM0` on Linux).

**Windows PowerShell:**

```powershell
$p = New-Object System.IO.Ports.SerialPort COM4,115200,None,8,One
$p.DtrEnable = $true
$p.Open()
while ($true) {
    if ($p.BytesToRead) { Write-Host -NoNewline $p.ReadExisting() }
    Start-Sleep -Milliseconds 50
}
```

**Linux / WSL (with usbipd) or macOS:**

```bash
stty -F /dev/ttyACM0 115200 raw -echo && cat /dev/ttyACM0
```

Logs print timestamped event lines tagged by subsystem (`[BOOT]`, `[WIFI]`, `[NTP ]`, `[BT  ]`, `[FTP ]`, `[SHOT]`, `[BL  ]`, `[KEY ]`) with zero per-frame spam.
