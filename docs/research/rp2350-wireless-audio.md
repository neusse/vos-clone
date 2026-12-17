# RP2350B CYW43439 Wi-Fi + BTstack HID Mouse Coexistence, RAM Budget, and Dual-PWM Audio Architecture

**Target Hardware:** ClockworkPi PicoCalc + Pimoroni Pico Plus 2 W (`pimoroni_pico_plus2_w_rp2350`: RP2350B dual Cortex-M33 @ 150 MHz with FPU, 520 KB SRAM, 16 MB QSPI Flash, 8 MB QMI PSRAM, Infineon CYW43439 Wi-Fi 4 + BT 5.2 via RM2 module)  
**SDK Baseline:** Raspberry Pi Pico SDK 2.2.0 (`/home/neusse/cp_pi/sdk`, BTstack v1.6.2+, lwIP, mbedTLS 3.6.2, `cyw43-driver`)  
**Scope:** Wayfinder research ticket [#4](https://github.com/neusse/vos-clone/issues/4) for `neusse/vos-clone`

---

## Executive Summary & Recommendations

| Topic | Finding / Recommendation |
|---|---|
| **Wi-Fi + BTstack Coexistence** | **Supported simultaneously** on `pimoroni_pico_plus2_w_rp2350` via shared gSPI bus (`cybt_shared_bus`) and a single `async_context` (`pico_cyw43_arch_lwip_threadsafe_background` + `pico_btstack_cyw43`). **Critical caveat:** Pico SDK's `cybt_shared_bus_driver.c` explicitly documents and asserts (`CYBT_CORRUPTION_TEST`) against backplane register corruption when Wi-Fi and BT are saturated simultaneously. Steady-state **HTTP radio (16–40 KB/s) + connected BT HID mouse (~1–2 KB/s)** is well within safe headroom, **provided** active Wi-Fi scans/joins and BT inquiry/BLE scanning are serialized and controller-to-host HCI flow control is enabled. Expose a user Wi-Fi/BT/Coex toggle as fallback. |
| **BT Mouse Protocol** | Prefer **BLE HOGP** (`pico_btstack_ble` + `hids_client.c`, Report + Boot protocol) for modern portable mice (lower radio duty cycle, better Wi-Fi coexistence); optionally link `pico_btstack_classic` (`hid_host.c`) for legacy Classic BT mice if dual-mode compatibility is desired. |
| **Flash/PSRAM Safety Hazard** | BTstack persists pairing keys via `btstack_flash_bank.c` -> `flash_safe_execute()`. On dual-core RP2350, Core 1 **must** call `flash_safe_execute_core_init()` or flash writes will assert/panic. Flash erases (~45 ms) take QMI offline for **both** Flash (CS0) and PSRAM (CS1), and `hardware_flash/flash.c` resets QMI CS1 write mode if OTP `FLASH_DEVINFO` enables CS1. Keep audio DMA buffers strictly in **internal SRAM**. |
| **Hardware Resources (Zero Conflicts)** | CYW43439 uses GP23/24/25/29, 1 PIO SM (6 instructions), and 2 DMA channels. Zero pin conflict with PicoCalc LCD (SPI1 GP10–15), Keyboard (I2C1 GP6–7), SD (SPI0 GP16–19/22), Audio (PWM5 GP26–27), or PSRAM (CS1 GP47). |
| **SRAM & PSRAM Budget** | Full wireless stack (CYW43 + lwIP HTTP + BTstack HID) fits in **~75–90 KB SRAM** alongside the existing 204.8 KB RGB565 framebuffer (~220+ KB internal SRAM left over out of 520 KB). Use the **8 MB PSRAM** for large compressed MP3/HTTP radio jitter buffers (256–512 KB = 16–32 s at 128 kbps). |
| **MP3 Decoder Choice** | **`minimp3`** (`lieff/minimp3`, **CC0-1.0** public domain). On RP2350 Cortex-M33 @ 150 MHz with hardware FPU, decodes 44.1 kHz stereo frames in ~2.5–4.5 ms (~10–17% of Core 1). Total RAM ~22 KB (`mp3dec_t` 6.6 KB + `mp3dec_scratch_t` ~15.6 KB — **must** allocate scratch statically or give Core 1 >= 24 KB stack since SDK default `PICO_CORE1_STACK_SIZE` is only 2 KB). |
| **Dual-PWM Core-1 Audio** | `GP26` = **PWM5A** and `GP27` = **PWM5B** share **PWM Slice 5**. A single **32-bit ping-pong DMA** transfer to `&pwm_hw->slice[5].cc` atomically updates both L/R channels with zero skew. Run Core 1 as a unified PCM mixer (Synth + SFX + SD MP3 + HTTP Radio) at 44.1 kHz (`TOP=3400`, 11.73-bit native) or 4× oversampled 176.47 kHz (`TOP=849` + 1st-order noise shaping -> ~13-bit effective SNR). |

---

## Part 1: CYW43439 Wi-Fi (lwIP) + BTstack HID Mouse Host on RP2350B

### 1.1 Board Pinout & Hardware Resource Verification

Primary sources:
- SDK board header: `/home/neusse/cp_pi/sdk/src/boards/include/boards/pimoroni_pico_plus2_w_rp2350.h`
- Project pin map: `src/hal/picocalc/picocalc_pins.h`
- RP2350 hardware limits: `/home/neusse/cp_pi/sdk/src/rp2350/hardware_regs/include/hardware/platform_defs.h` (`NUM_DMA_CHANNELS=16`, `NUM_PIOS=3`, `NUM_PWM_SLICES=12`) and `addressmap.h` (`SRAM_BASE=0x20000000`, `SRAM_END=0x20082000` -> **520 KB** SRAM).

`pimoroni_pico_plus2_w_rp2350.h` sets `PICO_PLATFORM=rp2350`, `PICO_CYW43_SUPPORTED=1`, `PICO_RP2350A=0` (RP2350B 48-GPIO package), `PICO_FLASH_SIZE_BYTES=(16*1024*1024)`, `PICO_RP2350_A2_SUPPORTED=1`, and maps the onboard RM2 (CYW43439) wireless module to:

| Signal | GPIO | Notes / Conflict Check vs `picocalc_pins.h` |
|---|---|---|
| `CYW43_DEFAULT_PIN_WL_REG_ON` | GP23 | Free (PicoCalc uses GP6–7, GP10–19, GP22, GP26–27) |
| `CYW43_DEFAULT_PIN_WL_DATA_OUT/IN/HOST_WAKE` | GP24 | Shared half-duplex gSPI data + level-high host-wake IRQ; Free |
| `CYW43_DEFAULT_PIN_WL_CS` | GP25 | Free |
| `CYW43_DEFAULT_PIN_WL_CLOCK` | GP29 | Free |
| `PIMORONI_PICO_PLUS2_W_PSRAM_CS_PIN` | GP47 | Used by `picocalc_psram.c` (`GPIO_FUNC_XIP_CS1`) |
| `PICO_VSYS_PIN` / `CYW43_USES_VSYS_PIN=1` | GP43 | If reading VSYS ADC directly, must wrap in `cyw43_thread_enter()`/`exit()`. PicoCalc reads battery via STM32 I2C1 (`0x1F`), so no conflict. |

**PIO & DMA Usage of CYW43439:**
- **PIO (`cyw43_bus_pio_spi.c:107–120`, `cyw43_bus_pio_spi.pio:17–28`):** Claims **1 PIO state machine** and loads the 6-instruction program `spi_gap01_sample0` (default for high CPU speed) via `pio_claim_free_sm_and_add_program_for_gpio_range()` across GP24–GP29 (within GPIO base 0–31). Default clock divider is `CYW43_PIO_CLOCK_DIV_INT=2`, `FRAC8=0` (`pico/cyw43_driver.h:65–74`), giving 37.5 MHz gSPI clock at `clk_sys = 150 MHz` (2 PIO cycles per bit). Leaves **11 of 12 PIO state machines** free across RP2350's 3 PIO blocks.
- **DMA (`cyw43_bus_pio_spi.c:153–154`):** Permanently claims **2 DMA channels** (`dma_out`, `dma_in`). With LCD SPI1 claiming 1 channel (`picocalc_display.c:114`), **13 of 16 DMA channels** remain free for audio and SD card transfers.

---

### 1.2 Exact CMake Targets & Execution Architecture

Primary sources:
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_cyw43_arch/CMakeLists.txt`
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_cyw43_driver/CMakeLists.txt`
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_btstack/CMakeLists.txt`
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_lwip/CMakeLists.txt`

#### Recommended CMake Linkage

```cmake
target_link_libraries(vos_picocalc PRIVATE
    pico_stdlib
    pico_multicore
    pico_flash
    hardware_spi
    hardware_dma
    hardware_i2c
    hardware_pwm
    hardware_clocks
    hardware_sync

    # Wi-Fi + lwIP (NO_SYS=1) on shared async_context
    pico_cyw43_arch_lwip_threadsafe_background

    # Bluetooth (BTstack) on the same CYW43 shared gSPI bus + async_context
    pico_btstack_cyw43
    pico_btstack_ble        # BLE HOGP HID Mouse Host (hids_client.c)
    pico_btstack_classic    # Optional: Classic BT HID Mouse Host (hid_host.c)

    # Optional lwIP apps for Internet Radio
    pico_lwip_http          # Optional (or custom minimal HTTP/ICY TCP client on raw altcp/tcp)
    # pico_lwip_mbedtls     # Only if HTTPS radio streams are required (adds ~35-50 KB RAM/session)
)

# Must expose directory containing lwipopts.h and btstack_config.h
target_include_directories(vos_picocalc PRIVATE
    src
    src/hal/picocalc
    src/net        # lwipopts.h, btstack_config.h
)
```

**What linking `pico_btstack_cyw43` automatically pulls in (`pico_cyw43_driver/CMakeLists.txt:111–131`):**
- Defines `CYW43_ENABLE_BLUETOOTH=1`, which automatically switches the embedded CYW43439 firmware blob from `w43439A0_7_95_49_00_combined.h` (Wi-Fi only) to `wb43439A0_7_95_49_00_combined.h` (Wi-Fi + BT coexistence firmware) (`cyw43_configport.h:69–73`).
- Links `pico_btstack_base`, `pico_btstack_flash_bank`, `pico_btstack_run_loop_async_context`, `pico_cyw43_arch`, and `pico_btstack_hci_transport_cyw43`.
- Enables F1 (backplane Bluetooth) interrupts on the CYW43439 (`cyw43_ll.c:1484–1486`, `1682–1685`).

#### Execution Model: `threadsafe_background` vs `poll`

Inspecting `cyw43_arch_threadsafe_background.c` and `cyw43_arch_poll.c`, **both** call:
```c
cyw43_driver_init(context);
lwip_nosys_init(context);      // if CYW43_LWIP
btstack_cyw43_init(context);   // if CYW43_ENABLE_BLUETOOTH
```
on the **same** `async_context_t` singleton:
- **`pico_cyw43_arch_lwip_threadsafe_background` (Recommended for V OS):**
  - Uses a low-priority user IRQ (`PICO_LOWEST_IRQ_PRIORITY`, `async_context_threadsafe_background.c:21`) plus an alarm pool on the core where `cyw43_arch_init()` is called (Core 0).
  - CYW43 GP24 host-wake IRQ (`CYW43_GPIO_IRQ_HANDLER_PRIORITY=0x40`, `cyw43_driver.c:16`) disables itself and sets `cyw43_poll_worker` pending on the `async_context`. That worker drains Wi-Fi frames into lwIP and invokes `cyw43_bluetooth_hci_process()` -> `btstack_run_loop_poll_data_sources_from_irq()`, dispatching BTstack in the same serialized low-priority IRQ context (`btstack_hci_transport_cyw43.c:177–181`, `btstack_run_loop_async_context.c:103–106`).
  - **Pros:** Wireless packets, TCP ACKs, and BT HID mouse reports continue servicing smoothly even while Core 0 blocks in `picocalc_display_present()` (SPI1 DMA wait ~4 ms for 320×320 RGB565 @ 40 MHz) or FatFs SD I/O.
  - **Mandatory rules:**
    1. `NO_SYS=1` and `MEM_LIBC_MALLOC=0` are compile-time enforced (`cyw43_arch_threadsafe_background.c:21–27`) because lwIP runs in IRQ context and `malloc()` is not IRQ-safe.
    2. All lwIP API calls from main/application code must be wrapped in `cyw43_arch_lwip_begin()` / `cyw43_arch_lwip_end()` (which acquire the `async_context` recursive mutex).
    3. BTstack callbacks execute inside the `async_context` lock; application calls into BTstack from main code should use `btstack_run_loop_execute_on_main_thread()` or `async_context_acquire_lock_blocking(cyw43_arch_async_context())`.
- **`pico_cyw43_arch_lwip_poll` (Alternative):**
  - Zero background IRQ dispatch — requires the main loop to call `cyw43_arch_poll()` frequently (< 5–10 ms). Simpler locking, but display/SD stalls introduce Wi-Fi TCP jitter and BT mouse lag.

---

### 1.3 Required Configuration Headers (`btstack_config.h` and `lwipopts.h`)

#### `btstack_config.h` Requirements (Verified against `btstack_hci_transport_cyw43.c:19–35` & `btstack_memory.c`)

`btstack_hci_transport_cyw43.c` enforces compile-time `#error` checks for CYW43439 shared-bus framing:
```c
// Mandatory for CYW43439 gSPI 4-byte HCI packet header + word alignment:
#define HCI_OUTGOING_PRE_BUFFER_SIZE 4
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT 4
#define HCI_ACL_PAYLOAD_SIZE (1691 + 4) // Or 255+4 for BLE-only (saves ~1.4 KB)

// Mandatory for shared-bus stability (prevents CYW43 4 KB BTSDIO_FWBUF_SIZE overrun):
#define ENABLE_HCI_CONTROLLER_TO_HOST_FLOW_CONTROL
#define MAX_NR_CONTROLLER_ACL_BUFFERS 3
#define MAX_NR_CONTROLLER_SCO_PACKETS 3
#define PICO_BTSTACK_CYW43_MAX_HCI_PROCESS_LOOP_COUNT 8 // Prevents BT starving lwIP

// BLE HOGP Mouse Host (when linking pico_btstack_ble):
#define ENABLE_LE_CENTRAL
#define ENABLE_GATT_CLIENT_PAIRING
#define ENABLE_LE_SECURE_CONNECTIONS
#define MAX_NR_HCI_CONNECTIONS 2
#define MAX_NR_GATT_CLIENTS 1
#define MAX_NR_HIDS_CLIENTS 1
#define MAX_NR_L2CAP_CHANNELS 4
#define MAX_NR_L2CAP_SERVICES 2
#define MAX_NR_WHITELIST_ENTRIES 4
#define MAX_NR_SM_LOOKUP_ENTRIES 3
#define NVM_NUM_DEVICE_DB_ENTRIES 4

// Classic BT HID Mouse Host (if also linking pico_btstack_classic):
#define ENABLE_L2CAP_ENHANCED_RETRANSMISSION_MODE
#define MAX_NR_HID_HOST_CONNECTIONS 1
#define MAX_NR_BTSTACK_LINK_KEY_DB_MEMORY_ENTRIES 2
#define NVM_NUM_LINK_KEYS 4

// Use static pools (no malloc in IRQ context):
// Do NOT define HAVE_MALLOC
#define HAVE_EMBEDDED_TIME_MS
#define HAVE_ASSERT
#define HCI_RESET_RESEND_TIMEOUT_MS 1000
#define ENABLE_SOFTWARE_AES128
#define ENABLE_MICRO_ECC_FOR_LE_SECURE_CONNECTIONS
```

**BLE HOGP vs Classic HID Mouse Host (`lib/btstack/example/`):**
- **BLE HOGP (`hog_host_demo.c` using `hids_client.c`, plus `hog_boot_host_demo.c` fallback):** Connects to GATT HID Service (`0x1812`), discovers Report Map (needs a ~500-byte `hid_descriptor_storage` buffer) and Report/Boot Mouse characteristics, pairs via SM (stores IRK/LTK in TLV flash bank), and receives mouse delta/button notifications. Most modern travel/Bluetooth 4.0–5.x mice support BLE HOGP, and BLE uses short periodic connection intervals (e.g., 7.5–15 ms) with minimal 2.4 GHz airtime contention against Wi-Fi.
- **Classic HID (`hid_host_demo.c` using `hid_host.c`):** Uses SDP client + L2CAP HID Control (`PSM 0x0011`) and HID Interrupt (`PSM 0x0013`) channels. Necessary only for older Bluetooth 2.1/3.0 mice. Dual-mode (linking both `pico_btstack_ble` and `pico_btstack_classic`) is fully supported by BTstack (`ENABLE_BLE=1` + `ENABLE_CLASSIC=1`) at modest extra flash (~35 KB) and SRAM (~4–6 KB).

#### `lwipopts.h` Requirements for HTTP Radio Streaming

Defaults in `lib/lwip/src/include/lwip/opt.h` (`MEM_SIZE=1600`, `TCP_MSS=536`, `TCP_WND=2144`) are too small for smooth WAN HTTP audio streaming. Recommended tuned configuration:
```c
#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0
#define MEM_LIBC_MALLOC             0   // Required for threadsafe_background
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (16 * 1024)
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              24  // 24 * ~1536 B ≈ 37 KB RX pbuf pool
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define TCP_MSS                     1460
#define TCP_WND                     (8 * TCP_MSS)  // 11,680 B window for WAN RTT
#define TCP_SND_BUF                 (4 * TCP_MSS)  // 5,840 B (HTTP GETs are small)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define MEMP_NUM_TCP_PCB            8
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_DHCP                   1
#define LWIP_IPV4                   1
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DNS                    1
#define LWIP_TCP_KEEPALIVE          1
#define LWIP_CHKSUM_ALGORITHM       3
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0
```

---

### 1.4 Simultaneous Wi-Fi + Bluetooth Reliability & Critical Gotchas

#### Finding 1: Shared Bus Register Corruption Under Concurrent Saturation (`CYBT_CORRUPTION_TEST`)

Direct inspection of `/home/neusse/cp_pi/sdk/src/rp2_common/pico_cyw43_driver/cybt_shared_bus/cybt_shared_bus_driver.c` reveals a critical SDK-acknowledged limitation:

- **Lines 16–17:**
  ```c
  // Bluetooth register corruption occurs if both wifi and bluetooth are fully utilised.
  #define CYBT_CORRUPTION_TEST 1
  ```
- **Lines 394–400 (`cybt_toggle_bt_intr`):** If a read of `HOST_CTRL_REG_ADDR` (`0x18000d6c`) over the shared gSPI backplane returns unexpected bits, the SDK immediately executes:
  ```c
  panic("cyw43 btsdio register corruption");
  ```
- **Lines 517–530 (`cybt_get_bt_buf_index`):** Asserts that all four circular buffer indices (`h2b_in/out`, `b2h_in/out`) are `< BTSDIO_FWBUF_SIZE` (`0x1000` = 4096 bytes).

**Root cause & practical impact for V OS:**
1. The CYW43439 shares **both** a single 2.4 GHz radio/antenna (time-division multiplexed internally by `wb43439A0` firmware) **and** a single half-duplex PIO gSPI bus (`cyw43_bus_pio_spi.c`) between Wi-Fi (Function 2) and Bluetooth HCI (Function 1 backplane RAM rings).
2. **Simultaneous steady-state operation IS viable** for V OS's target workload:
   - HTTP MP3 radio (128–192 kbps = 16–24 KB/s, ~15–20 TCP packets/sec) + connected BLE/Classic HID mouse (~60–125 small reports/sec = ~1–2 KB/s) uses < 5% of the gSPI bus (~37.5 Mbps raw) and modest radio airtime.
3. **Concurrent heavy bursts / scanning MUST be avoided (operation serialization):**
   - **Never** run `cyw43_wifi_scan()` or `cyw43_arch_wifi_connect_*()` concurrently with BT Classic inquiry (`gap_inquiry_start`) or active BLE scanning (`gap_start_scan`). Pause BT scanning while scanning/joining Wi-Fi, and pause/defer Wi-Fi scans while pairing a new BT mouse.
   - Keep `ENABLE_HCI_CONTROLLER_TO_HOST_FLOW_CONTROL` enabled and `MAX_NR_CONTROLLER_ACL_BUFFERS 3` so the controller cannot overflow the 4 KB `BTSDIO_FWBUF_SIZE` ring while lwIP services a burst of TCP packets.
   - Provide a clean Settings toggle (**Wi-Fi + BT Coex / Wi-Fi Only / BT Only / Airplane Mode**) so users can disable either radio for battery life or troubleshooting without rebooting (`cyw43_arch_disable_sta_mode()` / `hci_power_control(HCI_POWER_OFF)`).

#### Finding 2: BTstack Flash Pairing Writes vs Dual-Core Audio & QMI PSRAM

Primary sources:
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_btstack/btstack_flash_bank.c:77, 146`
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_btstack/include/pico/btstack_flash_bank.h:18–31`
- `/home/neusse/cp_pi/sdk/src/rp2_common/pico_flash/include/pico/flash.h:22–77`
- `/home/neusse/cp_pi/sdk/src/rp2_common/hardware_flash/flash.c:97–128`
- `src/hal/picocalc/picocalc_psram.c:87–122`

When a BT mouse pairs or updates bonding keys, `btstack_cyw43.c:28–45` writes to the 8 KB TLV flash bank (`PICO_FLASH_BANK_TOTAL_SIZE = 2 * 4096 B`, placed 3 sectors before the end of 16 MB flash on RP2350 to preserve the final sector for errata RP2350-E10). Each erase/write calls `flash_safe_execute(..., UINT32_MAX)`:

1. **Dual-core lockout requirement:** When Core 1 is launched via `multicore_launch_core1*()`, Core 1 **must** call `flash_safe_execute_core_init()` at startup (unless Core 1 executes 100% from SRAM with `PICO_FLASH_ASSUME_CORE1_SAFE=1` and never touches Flash or PSRAM). Otherwise `flash_safe_execute()` fails/asserts (`PICO_FLASH_ASSERT_ON_UNSAFE=1`).
2. **Audio glitch prevention during pairing:** A 4 KB flash sector erase stalls XIP for ~30–50 ms, locking out **both** QSPI Flash (CS0) and QMI PSRAM (CS1). Audio DMA buffers must live in **internal SRAM** (never PSRAM), and Core 1's DMA IRQ handler should be marked `__not_in_flash_func` (or briefly mute during pairing).
3. **RP2350 QMI CS1 PSRAM restore caveat (`hardware_flash/flash.c:97–118`):**
   - `flash_save_hardware_state()` cleans the XIP cache (`xip_cache_clean_all()`) and saves `qmi_hw->m[1].{timing, rcmd, rfmt}`.
   - However, if OTP `FLASH_DEVINFO` reports a CS1 RAM device (`Case 2` in `flash.c:110–118`), the ROM exits XIP on CS1 and SDK resets `qmi_hw->m[1].wfmt` and `wcmd` to 1-bit serial `0x02`, breaking QPI (`0xEB`/`0x38`) mode configured by `picocalc_psram.c`!
   - **Action item for implementation:** Verify `flash_devinfo_get_cs_size(1)` on the Pimoroni Pico Plus 2 W hardware; if non-zero, either re-enter QPI on CS1 via a custom `get_flash_safety_helper()` hook after `flash_range_erase/program`, or test a BT pairing cycle with PSRAM integrity check.

#### Finding 3: Licensing (`pico_btstack/LICENSE.RP`)

- Upstream BlueKitchen BTstack carries a BSD-3-Clause + non-commercial clause 4.
- Raspberry Pi's `src/rp2_common/pico_btstack/LICENSE.RP` grants a perpetual, worldwide, commercial-capable license specifically for **Raspberry Pi Pico W, Pico WH, Pico 2 W, Pico 2 WH, and RM2** (and Customer Products incorporating them). Because the Pimoroni Pico Plus 2 W integrates Raspberry Pi's **RM2** wireless module, it falls under `LICENSE.RP`.

---

### 1.5 Wireless Flash & SRAM Footprint Breakdown

| Component | Flash (ROM) | Static/Pool SRAM | Primary Source |
|---|---:|---:|---|
| CYW43439 Wi-Fi+BT FW + CLM (`wb43439A0`) | 232,061 B (~227 KB)* | — | `wb43439A0_7_95_49_00_combined.h:19374–19375` |
| CYW43439 BT Patch (`cyw43_btfw_43439`) | 6,970 B (~7 KB) | ~0.9 KB transient heap on init | `cyw43_btfw_43439.h:595`, `cybt_shared_bus.c:56–61` |
| `cyw43_state` (`cyw43_t` + `spid_buf[2048]`) | ~25 KB code | ~3.0 KB | `cyw43_internal.h:47–68`, `cyw43.h:108–152` |
| lwIP (tuned for HTTP radio, `NO_SYS=1`) | ~45–60 KB code | ~56–62 KB (`MEM_SIZE` 16 KB + 24 pbufs ~37 KB + PCBs/timers ~5 KB) | `lwip/opt.h`, `pico_lwip/CMakeLists.txt` |
| BTstack (BLE HOGP + optional Classic HID) | ~50–85 KB code + 8 KB TLV flash bank | ~12–18 KB (HCI RX/TX ~3.5 KB + static pools + 0.5 KB HID desc) | `btstack_hci_transport_cyw43.c:52`, `btstack_memory.c`, `btstack_flash_bank.h` |
| **Total Wireless (HTTP + BT HID)** | **~370–415 KB** (of 16 MB = 2.5%) | **~72–84 KB** (of 520 KB = 16%) | — |
| *Optional: mbedTLS 3.6.2 (HTTPS radio)* | *+80–120 KB* | *+35–50 KB per active TLS socket* | `lib/mbedtls` (`build_info.h`), `pico_lwip_mbedtls` |

*\*Note:* Wi-Fi-only firmware (`w43439A0`) is 225,174 B — enabling Bluetooth adds only ~7 KB to the WLAN blob plus 6,970 B for the BT patch (~14 KB total firmware delta). On RP2350, `pico_use_wifi_firmware_partition()` (`pico_cyw43_driver/CMakeLists.txt:192–251`) can optionally move the 227 KB blob to a dedicated flash partition so incremental UF2 flashes are faster, though with 16 MB Flash embedding it directly is simplest initially.

---

## Part 2: Lightweight C MP3 Decoders & Dual-PWM Core-1 Audio Engine

### 2.1 PicoCalc Dual-PWM Audio Hardware (`GP26` / `GP27`)

Primary sources:
- `src/hal/picocalc/picocalc_pins.h:32–33`: `PICOCALC_AUDIO_L_PIN = 26`, `PICOCALC_AUDIO_R_PIN = 27`
- `/home/neusse/cp_pi/sdk/src/rp2_common/hardware_pwm/include/hardware/pwm.h:85–135`:
  - `PWM_GPIO_SLICE_NUM(26) = (26 >> 1) & 7 = 5`, channel `26 & 1 = 0` (**PWM5A**, Left)
  - `PWM_GPIO_SLICE_NUM(27) = (27 >> 1) & 7 = 5`, channel `27 & 1 = 1` (**PWM5B**, Right)
  - `PWM_DREQ_NUM(5) = DREQ_PWM_WRAP5 = 37` (`hardware/regs/dreq.h:53`)
- `/home/neusse/cp_pi/sdk/src/rp2350/hardware_structs/include/hardware/structs/pwm.h:47–51`:
  - `pwm_hw->slice[5].cc` is a single **32-bit register**: bits `[15:0]` = Channel A (`GP26` Left), bits `[31:16]` = Channel B (`GP27` Right).
- ClockworkPi PicoCalc Mainboard V2.0 schematic (`github.com/clockworkpi/PicoCalc`): `GP26` and `GP27` each pass through an onboard RC low-pass filter (`R501/C502`, `R503/C504`) into the stereo speaker amp and 3.5 mm headphone jack.

**Critical hardware insight:**
- For square-wave beeps (current `picocalc_audio.c`), sharing Slice 5 forces L and R to the same pitch.
- For **PCM DAC audio**, sharing Slice 5 is a **major advantage**: packing `(uint32_t)duty_l | ((uint32_t)duty_r << 16)` lets a single **32-bit DMA transfer** (`DMA_SIZE_32`) to `&pwm_hw->slice[5].cc` update both stereo channels atomically on every wrap with **zero L/R phase skew** and **zero per-sample CPU overhead**.

#### PWM Carrier Frequency & Resolution Trade-offs at `clk_sys = 150 MHz`

| PWM Mode | `TOP` (`wrap`) | Carrier Freq | Native Resolution | Pacing DREQ | Pros / Cons |
|---|---:|---:|---:|---|---|
| **A: Direct 44.1 kHz** | `3400` (`clkdiv=1.0`) | `44,104.67 Hz` (+0.01%) | **11.73 bits** (0..3400) | `DREQ_PWM_WRAP5` | Simplest; 1 DMA word/sample (176 KB/s); 44.1 kHz carrier well above 20 kHz hearing, lightly filtered by RC stage. |
| **B: Direct 48.0 kHz** | `3124` (`clkdiv=1.0`) | `48,000.00 Hz` (exact) | **11.61 bits** (0..3124) | `DREQ_PWM_WRAP5` | Exact 48 kHz; requires resampling 44.1 kHz MP3s (avoid unless needed). |
| **C: 4× Oversampled + 1st-Order ΔΣ Noise Shaping (Recommended for Hi-Fi)** | `849` (`clkdiv=1.0`) | `176,470.6 Hz` (4× 44.118 kHz) | ~9.73 bits native -> **~13-bit effective SNR** in 0–20 kHz | `DREQ_PWM_WRAP5` (4 words/sample) | Carrier is 4× higher so PicoCalc's simple RC filter attenuates carrier ripple by an extra ~12 dB; 1st-order error feedback (`err += sample; out = err >> shift; err -= out << shift`) takes ~5 Cortex-M33 cycles/sample. |
| **D: Free-running High Carrier + Separate Pacer** | `1023` (`clkdiv=1.0`) | `146,484 Hz` | 10.00 bits | `dma_get_timer_dreq(0)` (`dma_timer_set_fraction`) or unused PWM slice | Low DMA buffer size (1 word/sample) with 146 kHz carrier, but loses noise-shaping gain (10-bit noise floor). |

*Note on sample-rate switching:* MP3 files and radio streams occur at 44.1 kHz, 48 kHz, 32 kHz, or 22.05 kHz. Updating `pwm_set_wrap(5, top)` dynamically (or running the mixer at 44.1 kHz with linear interpolation for other rates) cleanly handles any MP3 stream without changing `clk_sys` (which would disturb SPI1/I2C1/CYW43 PIO clocks!). **Never change `clk_sys` for audio.**

---

### 2.2 Lightweight C MP3 Decoder Comparison (RP2350 Cortex-M33 @ 150 MHz)

| Library | Arithmetic | Persistent State | Scratch / Stack RAM | Flash Code | Est. CPU @ 150 MHz (44.1 kHz Stereo 128–320 kbps) | License | Streaming Suitability |
|---|---|---:|---:|---:|---|---|---|
| **`minimp3`** (`lieff/minimp3`) | Single-precision float (uses RP2350 Cortex-M33 hardware FPU) | **`mp3dec_t` = 6,668 B** (`mdct_overlap` 2304 B + `qmf_state` 3840 B + reservoir 524 B) | **`mp3dec_scratch_t` ≈ 15.6 KB** (`grbuf` 4608 B + `syn` 8448 B + `maindata` 1951 B + misc ~600 B) | ~20–28 KB | **~2.5–4.5 ms / 26.12 ms frame (~10–17% of 1 core)** with `-O3` | **CC0-1.0 (Public Domain)** | **Excellent** — raw `mp3dec_decode_frame(dec, buf, bytes, pcm, &info)` feeds directly from a ring buffer. |
| **`dr_mp3`** (`mackron/dr_libs`) | Single-precision float (embeds `minimp3`) | `drmp3` ≈ **28–32 KB** (embeds `mp3dec_t` + 16 KB `DRMP3_DATA_CHUNK_SIZE` + decoded `pcmFrames` buffer) | Same **~15.6 KB** stack scratch per decode | ~30–40 KB | Same (~10–17% of 1 core) | **Public Domain / MIT-0** | Good (callback-based `onRead`), but heavier RAM and hidden internal chunk buffer. |
| **`libhelix-mp3`** (RealNetworks Helix DNA) | Pure 32-bit fixed-point (ARM Thumb-2/DSP asm) | `MP3DecInfo` + sub-structs ≈ **24–28 KB** total (heap or static patch) | ~2–3 KB stack | ~30–45 KB (+ const tables) | **~10–15% of 1 core** (~15–22 MHz; also runs real-time on FPU-less Hazard3 RISC-V) | **RPSL / RCSL** (reciprocal source license) | Good (`MP3FindSyncWord` + `MP3Decode`), C99 multi-file build. |
| **`libmad`** | 32-bit fixed-point | ~18–25 KB | ~8 KB | ~60 KB | ~15–20% of 1 core | **GPLv2** | Good, but GPLv2 is restrictive. |

#### Critical `minimp3` Implementation Gotcha on RP2350 Core 1

- **Default Core 1 stack overflow trap:** In Pico SDK 2.2.0 (`pico_multicore/include/pico/multicore.h:32–37`), `PICO_CORE1_STACK_SIZE` defaults to **`0x800` (2,048 bytes)**. Calling `mp3dec_decode_frame()` directly allocates `mp3dec_scratch_t` (~15.6 KB) on the stack and **immediately corrupts memory / HardFaults**!
- **Fix (use both):**
  1. Launch Core 1 with `multicore_launch_core1_with_stack(audio_core1_entry, s_core1_stack, sizeof(s_core1_stack))` with an explicit stack (`>= 4–8 KB` if scratch is moved static, or `>= 24 KB` if left on stack), and set `PICO_CORE1_STACK_SIZE=0` to avoid wasting the unused default 2 KB `.stack1`.
  2. Better yet, apply a 3-line patch to `minimp3.h` (or allocate a static `mp3dec_scratch_t` in Core 1 BSS) so `mp3dec_decode_frame()` uses zero large stack frames; also define `MINIMP3_ONLY_MP3` (strips MP1/MP2 code) and `MINIMP3_NO_SIMD` (Cortex-M33 has no NEON).
- **Performance validation:** On ARM Cortex-M33 with hardware FPU (`-mcpu=cortex-m33 -mfpu=fpv5-sp-d16 -mfloat-abi=hard`, which Pico SDK enables by default for RP2350 ARM), compile `minimp3`'s implementation TU with `-O3` (and optionally `__not_in_flash_func` for inner IMDCT/QMF hot loops if flash XIP cache contention with Core 0 is observed).

---

### 2.3 Core-1 DMA Audio Engine & Mixing Pipeline

#### Core Allocation & Dataflow

```
CORE 0 (UI + Storage + Wireless)                  CORE 1 (Real-Time Audio Engine)
────────────────────────────────                  ───────────────────────────────
[GUI / WM / Apps / SPI1 LCD DMA]                  [MP3 Decoder: minimp3]
[I2C1 Keyboard + Battery PMU]                        ▲ pulls compressed bytes (2–4 KB staging)
[FatFs SD Card (SPI0)] ──┐                           │
                         ├──► [PSRAM SPSC Ring] ─────┘ (256–512 KB in 8 MB QMI PSRAM)
[CYW43439 Wi-Fi + lwIP] ─┘     (compressed MP3)
  (threadsafe_background)                         [Polyphonic Synth (wavetable/FM/ADSR)]
[CYW43439 BTstack HID] ──► Mouse Events           [SFX / Beep Voice Pool (4–8 voices)]
                                                     │
                                                     ▼ (int32 stereo accumulator + soft clip + master vol)
                                                  [PWM Duty / ΔΣ Noise Shaper]
                                                     │
                                                     ▼
                                                  [Ping-Pong SRAM Buffers A & B (Internal SRAM)]
                                                     │  DMA Ch X ◄──chain──► DMA Ch Y (32-bit, DREQ_PWM_WRAP5)
                                                     ▼
                                                  [&pwm_hw->slice[5].cc] ──► GP26 (L) & GP27 (R)
```

#### Ping-Pong DMA Design Details

1. **Two chained DMA channels (`dma_a`, `dma_b`):**
   - `dma_a` transfers `AUDIO_BUF_FRAMES` 32-bit words (or `4 * AUDIO_BUF_FRAMES` in 4× oversampled mode) from `s_pwm_buf[0]` to `&pwm_hw->slice[5].cc`, paced by `DREQ_PWM_WRAP5`, and chains (`channel_config_set_chain_to`) to `dma_b` upon completion.
   - `dma_b` transfers `s_pwm_buf[1]` and chains back to `dma_a`.
   - **Buffer sizing:**
     - **Direct 44.1 kHz (`TOP=3400`):** 512 stereo frames per half-buffer = `512 × 4 B = 2,048 B` × 2 = **4 KB SRAM**, latency **11.6 ms** per half-buffer.
     - **4× Oversampled 176.47 kHz (`TOP=849` + ΔΣ shaping):** 256 stereo frames × 4 sub-samples = `1,024 × 4 B = 4,096 B` × 2 = **8 KB SRAM**, latency **5.8 ms** (or 512 frames = **16 KB SRAM**, 11.6 ms latency — very comfortable margin for MP3 decoding which produces 1,152 samples/call = 26.12 ms!).
   - **DMA IRQ routing:** Route `DMA_IRQ_1` exclusively to Core 1 (leaving `DMA_IRQ_0` available for Core 0 peripherals). The ISR (`__not_in_flash_func`) clears the IRQ, resets the finished channel's `read_addr` back to its buffer start, records which half-buffer is free, and executes `__sev()` to wake Core 1 from `__wfe()`.
2. **Unified Mixing for All 4 Audio Sources:**
   - **SFX / UI Beeps:** Lightweight 4-voice tone/envelope/PCM-oneshot pool controlled from Core 0 via a lock-free command ring (replaces the blocking/monophonic beep in `picocalc_audio.c`).
   - **Synth:** Wavetable/oscillator/ADSR voices computed directly in Core 1's render callback (at 44.1 kHz, 8 stereo wavetable+envelope voices take < 5% of Core 1).
   - **MP3 (SD Card or HTTP Radio):** Core 1 decodes 1 MP3 frame (1,152 stereo `int16_t` samples = 4,608 B) into a small decoded PCM ring buffer (~9.2 KB = 2 frames in SRAM) whenever it drops below 1 frame, then mixes from that PCM ring into the active DMA half-buffer.
3. **HTTP Radio Stream Handling (Core 0 -> PSRAM Ring -> Core 1):**
   - **Protocol:** Use a lightweight custom TCP client over lwIP's raw `tcp_*` (or `altcp_*`) API rather than `pico_lwip_http` (`http_client.c` is designed for finite file downloads, not endless Icecast/Shoutcast streams).
   - **Stream features needed:**
     - Parse HTTP `301`/`302`/`307` redirects (very common on internet radio directories).
     - Send `Icy-MetaData: 1` (optional) and, if server responds with `icy-metaint: N`, strip the in-band metadata blocks (`1 + 16 * len_byte` bytes every `N` audio bytes) **before** pushing pure MP3 frames into the PSRAM ring buffer (otherwise `minimp3` will emit brief clicks on metadata chunks).
     - Pre-buffer **32–64 KB** (~2–4 seconds at 128 kbps) in the **256–512 KB PSRAM ring buffer** before signaling Core 1 to start playback.
     - Handle TCP backpressure via `tcp_recved(tpcb, len)` only after bytes are copied into the PSRAM ring; if the ring is near full, return `ERR_OK` without calling `tcp_recved` (or defer) so TCP flow control throttles the server naturally.
     - **HTTP vs HTTPS:** Prefer plain HTTP radio streams in v1 (zero TLS RAM overhead). If HTTPS streams are later required, link `pico_lwip_mbedtls` and budget ~40–50 KB extra SRAM (or enable TLS max-fragment-length / PSRAM-backed mbedTLS allocator, noting PSRAM stalls during BT flash writes).
4. **SD Card MP3 Playback:**
   - Core 0 reads 4–8 KB chunks from FatFs over SPI0 (`GP16–19`) whenever the PSRAM compressed ring drops below a watermark (e.g., < 64 KB). Decoupling SD SPI0 I/O on Core 0 from MP3 decoding on Core 1 eliminates SPI/filesystem blocking from the audio path and keeps all FatFs access single-core (thread-safe without mutexes).

---

## Part 3: Consolidated RP2350B System Resource Budget

### Internal SRAM (520 KB Total: `0x20000000` – `0x20082000`)

| Subsystem | SRAM Budget | Notes |
|---|---:|---|
| Display Framebuffer (`320×320` RGB565) | **204.8 KB** | Currently static in `hal_picocalc.c:29` (fast DMA to SPI1 LCD) |
| CYW43439 Driver (`cyw43_state` + `spid_buf`) | **3.0 KB** | Static |
| lwIP TCP/IP (tuned for HTTP radio) | **60.0 KB** | 16 KB heap + 24×1.5 KB pbufs + PCBs/ARP/DNS |
| BTstack (BLE HOGP + Classic HID) | **16.0 KB** | Static pools + HCI RX/TX buffers + 500 B HID descriptor |
| `minimp3` Decoder (`mp3dec_t` + static scratch + staging) | **26.0 KB** | 6.6 KB state + 15.6 KB scratch + 4 KB compressed staging |
| Audio PCM Ring + Ping-Pong PWM DMA Buffers | **25.0 KB** | 9.2 KB decoded PCM ring + 16 KB (4× oversampled) or 4 KB (1×) DMA |
| Synth + SFX State + Core 1 Stack | **12.0 KB** | 8 KB Core 1 stack + 4 KB wavetables/voices |
| Core 0 Stack + GUI/WM + Apps + FatFs | **35.0 KB** | Stacks, window structs, FatFs 4 KB sector/work buffers |
| **Total Allocated Internal SRAM** | **~382 KB** | **~138 KB free SRAM headroom** (sufficient even for optional TLS + future apps!) |

### External QMI PSRAM (8,192 KB Total: `0x11000000` – `0x11800000`)

| Allocation | PSRAM Budget | Notes |
|---|---:|---|
| Compressed MP3 / HTTP Radio Jitter Ring | **512 KB** | 32 s buffer @ 128 kbps; 12.8 s @ 320 kbps |
| Future App Heaps / Double Buffers / Large Assets | **7,680 KB** | Plenty of headroom (`hal_psram_alloc`) |

### Peripheral & Core Budget

| Resource | Available on RP2350B | Allocated | Remaining |
|---|---:|---:|---:|
| **PIO State Machines** | 12 (3 PIO blocks) | 1 (CYW43 gSPI) | **11** |
| **DMA Channels** | 16 | 5 (1 LCD + 2 CYW43 + 2 Audio Ping-Pong; +1–2 optional SD SPI0) | **9–11** |
| **PWM Slices** | 12 | 1 (Slice 5: GP26 L / GP27 R) | **11** |
| **SPI / I2C** | 2 SPI / 2 I2C | SPI0 (SD), SPI1 (LCD), I2C1 (KBD/PMU) | I2C0 free |
| **Core 1 CPU @ 150 MHz** | 100% | ~12–17% MP3 + ~5% Synth/Mixer/Noise-Shaper = **~20–25%** | **~75–80% free** |

---

## Primary Sources Cited

1. **Pico SDK 2.2.0 (`/home/neusse/cp_pi/sdk`):**
   - `pico_sdk_version.cmake` (SDK 2.2.0)
   - `src/boards/include/boards/pimoroni_pico_plus2_w_rp2350.h` (RP2350B, 16 MB flash, PSRAM GP47, CYW43 GP23/24/25/29, VSYS GP43)
   - `src/rp2350/hardware_regs/include/hardware/platform_defs.h`, `regs/addressmap.h`, `regs/dreq.h` (520 KB SRAM, 16 DMA, 3 PIO, 12 PWM, `DREQ_PWM_WRAP5=37`)
   - `src/rp2350/hardware_structs/include/hardware/structs/pwm.h` & `src/rp2_common/hardware_pwm/include/hardware/pwm.h` (GP26/27 -> PWM5A/5B, 32-bit `cc` register)
   - `src/rp2_common/pico_cyw43_arch/CMakeLists.txt`, `cyw43_arch.c`, `cyw43_arch_threadsafe_background.c`, `cyw43_arch_poll.c`
   - `src/rp2_common/pico_cyw43_driver/CMakeLists.txt`, `cyw43_driver.c`, `cyw43_bus_pio_spi.c`, `cyw43_bus_pio_spi.pio`, `btstack_cyw43.c`, `btstack_hci_transport_cyw43.c`, `include/cyw43_configport.h`
   - `src/rp2_common/pico_cyw43_driver/cybt_shared_bus/cybt_shared_bus.c`, `cybt_shared_bus_driver.c` (`CYBT_CORRUPTION_TEST`, lines 16–17, 394–400, 517–530), `cybt_shared_bus_driver.h` (`BTSDIO_FWBUF_SIZE=0x1000`)
   - `lib/cyw43-driver/src/cyw43.h`, `cyw43_internal.h`, `cyw43_ll.c`, `firmware/wb43439A0_7_95_49_00_combined.h`, `firmware/w43439A0_7_95_49_00_combined.h`, `firmware/cyw43_btfw_43439.h`
   - `src/rp2_common/pico_btstack/CMakeLists.txt`, `LICENSE.RP`, `btstack_flash_bank.c`, `include/pico/btstack_flash_bank.h`, `btstack_run_loop_async_context.c`
   - `lib/btstack/CHANGELOG.md` (v1.6.2+), `src/btstack_memory.c`, `src/hci.h`, `example/hid_host_demo.c`, `example/hog_boot_host_demo.c`, `example/hog_host_demo.c`
   - `src/rp2_common/pico_lwip/CMakeLists.txt`, `lwip_nosys.c`, `lib/lwip/src/include/lwip/opt.h`, `lib/mbedtls/include/mbedtls/build_info.h` (3.6.2)
   - `src/rp2_common/pico_flash/include/pico/flash.h`, `src/rp2_common/hardware_flash/flash.c` (`flash_rp2350_restore_qmi_cs1`, lines 97–118)
   - `src/rp2_common/pico_multicore/include/pico/multicore.h` (`PICO_CORE1_STACK_SIZE=0x800`)
   - `src/rp2_common/hardware_dma/include/hardware/dma.h` (`dma_timer_set_fraction`, `dma_get_timer_dreq`)
2. **`vos-clone` HAL Sources:**
   - `CMakeLists.txt`, `src/hal/picocalc/picocalc_pins.h`, `picocalc_audio.c`, `picocalc_display.c`, `picocalc_psram.c`, `hal_picocalc.c`
3. **External Primary Sources:**
   - `lieff/minimp3` (`minimp3.h` — struct definitions `mp3dec_t`, `mp3dec_scratch_t`, CC0-1.0 license)
   - `mackron/dr_libs` (`dr_mp3.h` — `drmp3` struct, `DRMP3_DATA_CHUNK_SIZE`, Public Domain / MIT-0)
   - RealNetworks Helix DNA MP3 Decoder (`libhelix-mp3` — RPSL/RCSL license, fixed-point ARM Cortex-M footprint)
   - ClockworkPi PicoCalc Hardware Repository (`github.com/clockworkpi/PicoCalc` — `clockwork_Mainboard_V2.0_Schematic.pdf`, GP26/GP27 RC low-pass audio filters)
