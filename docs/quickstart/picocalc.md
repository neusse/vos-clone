# Quick Start: PicoCalc Hardware

Flash V OS onto a ClockworkPi PicoCalc upgraded with a Pimoroni Pico Plus 2 W and run your first **App** in under five minutes.

## Prerequisites

- ClockworkPi PicoCalc with a **Pimoroni Pico Plus 2 W** (RP2350B, 16 MB Flash, 8 MB QMI PSRAM, CYW43439 Wi-Fi/BT)
- FAT32-formatted MicroSD card (optional for booting, required for saving files, screenshots, Python/C programs, and settings)
- USB-C cable connected to your PC

## 1. Build or locate the firmware

From WSL2 (`Ubuntu-22.04`) inside the repository root:

```bash
./build_picocalc.sh
```

This produces `build-picocalc/vos_picocalc.uf2`.

## 2. Flash the Pimoroni Pico Plus 2 W

1. Hold the **BOOTSEL** button on the Pico Plus 2 W while powering on or plugging in USB-C.
2. Wait for the `RP2350` mass-storage drive to appear on your PC.
3. Copy `build-picocalc/vos_picocalc.uf2` onto the `RP2350` drive.
4. The PicoCalc reboots automatically into the V OS **Desktop**.

## 3. Verify hardware in System Info

At first boot, V OS opens [System Info](../reference/apps-and-shortcuts.md#system-info) automatically. Confirm:

- **PSRAM** reports `8192 KB`
- **Battery** reports a valid percentage from the **Southbridge**
- **SD** reports `Mounted` if a FAT32 MicroSD card is inserted (V OS creates the [Storage Root](../learn/index.md#storage-root-and-settings) folders automatically)

## 4. Navigate and open an App

1. Press `F1` to switch between [Cursor Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`CUR`, arrow keys steer pointer) and [Key Mode](../learn/index.md#cursor-mode-key-mode-and-bluetooth-mouse) (`KEY`, direct typing).
2. Press `F2` to open the `[V OS]` menu on the [Taskbar](../learn/index.md#desktop-windows-and-taskbar).
3. Open **Terminal**, type `shell`, then run:

```text
ccdemo
cc ui_demo.c
```

A movable native-C **Window** opens with a bouncing ball and clickable buttons. Press `Esc` or click `[x]` to close it.

## Next steps

- Read [Learn V OS](../learn/index.md) to understand every core concept in order.
- Follow [Connect Wi-Fi, Sync NTP Clock, and Transfer Files via FTP](../guides/wifi-ntp-and-ftp.md) to get online and copy files wirelessly.
- Follow [Pair and Use a Bluetooth Mouse](../guides/bluetooth-mouse.md) to bind a BLE or Classic mouse.
