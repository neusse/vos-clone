# Connect Wi-Fi, Sync NTP Clock, and Transfer Files via FTP

Join your 2.4 GHz Wi-Fi network, automatically synchronize the RP2350 hardware RTC, and copy screenshots or scripts wirelessly using WinSCP (or any passive-mode FTP client).

**Assumes:** [Storage Root and Settings](../learn/index.md#storage-root-and-settings), [Wireless: Wi-Fi, Auto-NTP RTC, and FTP Server](../learn/index.md#wireless-wi-fi-auto-ntp-rtc-and-ftp-server).

## 1. Join Wi-Fi and configure timezone

1. Open [Settings](../reference/apps-and-shortcuts.md#settings) from `[V OS] → System → Settings`.
2. Switch to the **WiFi/NTP** tab.
3. Click **Scan** to discover nearby 2.4 GHz access points (or type your SSID directly into the SSID field).
4. Click your network, enter your WPA2 password in the Password field, and click **Join**.
5. Set your timezone offset (`TZ: UTC+/-`) and `24h`/`12h` clock preference, then click **Save** so credentials persist to [`/System/config.ini`](../reference/terminal-and-config.md#systemconfigini).

Once connected, the [Taskbar](../learn/index.md#desktop-windows-and-taskbar) displays a green `WF` badge, NTP queries `pool.ntp.org` (falling back to `162.159.200.1`), and the local clock updates automatically.

## 2. Trigger or verify NTP from Terminal

Open [Terminal](../reference/apps-and-shortcuts.md#terminal) in shell mode (`shell`) and run:

```text
wifi
ntp
date
```

See [Terminal Commands](../reference/terminal-and-config.md#terminal-shell-commands) for command details.

## 3. Start the built-in FTP Server

1. Open `[V OS] → Utilities → FTP Server` (or run `ftp start` in **Terminal**).
2. Note the **Host** IP address shown inside the **FTP Server** **Window** (for example `192.168.1.221`).
3. While **FTP Server** is running, V OS automatically pauses Bluetooth and disables CYW43439 Wi-Fi sleep so transfers run at full speed.

## 4. Connect from WinSCP (or FileZilla)

Configure a new site in WinSCP with:

| Setting | Value (PicoCalc) | Value (Simulator) |
| :--- | :--- | :--- |
| **File protocol** | `FTP` | `FTP` |
| **Encryption** | `No encryption` | `No encryption` |
| **Host name** | IP shown in **FTP Server** (e.g. `192.168.1.221`) | `127.0.0.1` |
| **Port number** | `21` | `2121` |
| **User name** | `picocalc` (or `anonymous`) | `picocalc` |
| **Password** | `picocalc` (or blank for anonymous) | `picocalc` |
| **Passive mode** | Enabled (`PASV`) | Enabled (`PASV`) |

Browse `/Images/` to download screenshots, or upload `.py` / `.c` / `.vs` files to `/Python/`, `/C/`, and `/Apps/`. Uploads write atomically via `/System/.ftp_upload.tmp` so an interrupted transfer never corrupts an existing file.

## 5. Stop FTP and resume Bluetooth

Press `Space` inside **FTP Server** or close its **Window** (`[x]` or `Alt+Esc`). V OS restores normal Wi-Fi power management and automatically reconnects your bonded Bluetooth mouse.
