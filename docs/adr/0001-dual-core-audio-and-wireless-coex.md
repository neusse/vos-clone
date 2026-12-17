# Dual-Core Audio and CYW43439 Wireless Coexistence

Core 0 runs the Desktop UI, storage, VScript VM, and `pico_cyw43_arch_lwip_threadsafe_background` (lwIP + BTstack), while Core 1 runs the real-time `vos_audio` mixer (`minimp3` + Synth + SFX) feeding atomic 32-bit stereo ping-pong DMA on PWM Slice 5 (`GP26`/`GP27`). Wi-Fi and Bluetooth coexist on the shared CYW43439 gSPI bus (`wb43439A0` firmware), with active Wi-Fi scans/joins strictly serialized against BT scanning/pairing.

## Consequences

- **Audio DMA buffers must stay in internal SRAM** (never QMI PSRAM), and Core 1 must call `flash_safe_execute_core_init()` at startup with at least an 8 KB stack. BTstack bonding writes to the TLV flash bank (`btstack_flash_bank.c`), which locks out both Flash CS0 and PSRAM CS1 for ~45 ms during sector erase.
- **Active Wi-Fi and BT scans must never overlap**, because Pico SDK's `cybt_shared_bus_driver.c` panics (`CYBT_CORRUPTION_TEST`) under simultaneous bus saturation.
- **`minimp3` (CC0-1.0) scratch memory must be allocated statically** (~15.6 KB) rather than on Core 1's stack.
