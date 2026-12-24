# Pair and Use a Bluetooth Mouse

Bind a Bluetooth Low Energy (BLE HOGP) or Classic Bluetooth HID mouse to your PicoCalc so it reconnects automatically on future boots.

**Assumes:** [Cursor Mode, Key Mode, and Bluetooth Mouse](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse).

## 1. Put your mouse in pairing mode

Power on your BLE or Classic Bluetooth mouse and hold its pairing button until its pairing LED blinks rapidly.

## 2. Scan and pair in Settings

1. Open [Settings](../reference/apps-and-shortcuts.md#settings) (`[V OS] → System → Settings`).
2. Switch to the **BT Mouse** tab.
3. Click **Scan**. V OS scans for BLE HID (`0x1812` / mouse appearance) and Classic HID devices (pausing any active Wi-Fi scan to avoid radio contention).
4. Select your mouse from the discovered list and click **Pair / Connect**.
5. Wait for the status line to display `BLE: <mouse name>` (or Classic HID connected).

V OS stores the bond in RP2350 Flash TLV storage so you only need to pair once.

## 3. Daily use and auto-reconnect

- **Using mouse + keyboard together:** Move the mouse at any time while keeping the keyboard in [Key Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`KEY`) for uninterrupted typing.
- **Scroll wheel:** Works in **Files**, **Text Pad**, **Terminal**, **VScript**, and **Spreadsheet**.
- **Sleep / wake recovery:** If the mouse sleeps or disconnects, V OS switches back to [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`CUR`) automatically and probes in the background at a low duty cycle (2.5 s probe / 5.5 s Wi-Fi pause) so clicking the mouse wakes and reconnects it without starving Wi-Fi.
- **Clearing a bond:** Click **Forget** in `Settings → BT Mouse` to remove the stored bond and pair a different mouse.

## Troubleshooting

- **Mouse pairs but pointer does not move:** Open USB serial debug logging (see [Capture Screenshots and Read USB Serial Debug Logs](./screenshots-and-usb-logs.md)) and confirm `[BT  ] BLE HIDS connected` appears with a non-zero descriptor size (`desc=...B`).
- **Mouse disconnects while FTP Server is open:** This is intentional. Opening [FTP Server](../reference/apps-and-shortcuts.md#ftp-server) pauses Bluetooth so CYW43439 gives 100% of the 2.4 GHz radio to Wi-Fi transfers. Closing **FTP Server** reconnects the mouse automatically.
