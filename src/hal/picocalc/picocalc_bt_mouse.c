#include "core/vos_bt_mouse.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "picocalc_pins.h"

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/sync.h"

#include "btstack.h"
#include "btstack_tlv.h"
#include "ble/gatt-service/hids_client.h"
#include "classic/hid_host.h"

#include <stdio.h>
#include <string.h>

/* TLV tag for persisted bonded mouse record in BTstack flash bank */
#define TLV_TAG_VOSM ((((uint32_t)'V') << 24) | (((uint32_t)'O') << 16) | (((uint32_t)'S') << 8) | 'M')

typedef struct {
    bd_addr_t addr;
    uint8_t addr_type;
    uint8_t is_classic;
    char name[32];
} bonded_mouse_t;

static volatile vos_bt_state_t s_state = VOS_BT_OFF;
static char s_status_txt[36] = "BT Init...";
static bool s_bt_ready = false;

static vos_bt_dev_t s_found[VOS_BT_MAX_FOUND];
static int s_found_count = 0;

static bool s_has_bonded = false;
static bonded_mouse_t s_bonded;
static bonded_mouse_t s_target;

/* Active connection handles */
static hci_con_handle_t s_le_handle = HCI_CON_HANDLE_INVALID;
static uint16_t s_hids_cid = 0;
static uint16_t s_classic_hid_cid = 0;

/* Descriptor storage shared by BLE HIDS client & Classic HID host */
static uint8_t s_ble_desc_storage[2048];
static uint8_t s_classic_desc_storage[2048];
static uint32_t s_report_log_count = 0;

static btstack_packet_callback_registration_t s_hci_reg;
static btstack_packet_callback_registration_t s_sm_reg;
static btstack_timer_source_t s_conn_timer;
static btstack_timer_source_t s_reconn_timer;
static bool s_auto_reconnect = false;
static bool s_wifi_priority = false;
static bool s_bg_reconnect_attempt = false;

static const btstack_tlv_t *s_tlv_impl = NULL;
static void *s_tlv_ctx = NULL;

/* Accumulated mouse deltas (written in BTstack async callback, drained on Core 0 main loop) */
static volatile int16_t s_acc_dx = 0;
static volatile int16_t s_acc_dy = 0;
static volatile int8_t  s_acc_wheel = 0;
static volatile uint8_t s_cur_buttons = 0;
static volatile bool    s_has_delta = false;

/* Ensure QMI CS1 PSRAM stays writable after any BTstack TLV flash write */
static inline void ensure_psram_writable(void) {
    xip_ctrl_hw->ctrl |= XIP_CTRL_WRITABLE_M1_BITS;
}

static void save_bonded_mouse(const bonded_mouse_t *m) {
    s_bonded = *m;
    s_has_bonded = true;
    btstack_tlv_get_instance(&s_tlv_impl, &s_tlv_ctx);
    if (s_tlv_impl) {
        s_tlv_impl->store_tag(s_tlv_ctx, TLV_TAG_VOSM, (const uint8_t *)m, sizeof(*m));
        ensure_psram_writable();
    }
}

static void load_bonded_mouse(void) {
    btstack_tlv_get_instance(&s_tlv_impl, &s_tlv_ctx);
    if (s_tlv_impl) {
        int len = s_tlv_impl->get_tag(s_tlv_ctx, TLV_TAG_VOSM, (uint8_t *)&s_bonded, sizeof(s_bonded));
        if (len == (int)sizeof(s_bonded)) {
            s_has_bonded = true;
            return;
        }
    }
    s_has_bonded = false;
}

static void parse_hid_mouse_report(const uint8_t *desc_data, uint16_t desc_len,
                                   const uint8_t *report, uint16_t report_len,
                                   bool from_ble) {
    if (!report || report_len == 0) return;

    int32_t dx = 0, dy = 0, wheel = 0;
    uint8_t buttons = 0;
    bool parsed_any = false;

    const uint8_t *parse_rep = report;
    uint16_t parse_len = report_len;

    /* hids_client always prepends 1 byte report_id at report[0]; if the HID
     * descriptor defines NO Report ID, strip that synthetic leading 0x00 byte
     * so btstack_hid_parser reads from bit 0. */
    if (from_ble && desc_data && desc_len > 0 && parse_len > 1 &&
        btstack_hid_get_report_size_for_id(HID_REPORT_ID_UNDEFINED, HID_REPORT_TYPE_INPUT,
                                           desc_data, desc_len) > 0) {
        parse_rep++;
        parse_len--;
    }

    if (desc_data && desc_len > 0) {
        btstack_hid_parser_t parser;
        btstack_hid_parser_init(&parser, desc_data, desc_len, HID_REPORT_TYPE_INPUT, parse_rep, parse_len);
        while (btstack_hid_parser_has_more(&parser)) {
            uint16_t page = 0, usage = 0;
            int32_t val = 0;
            btstack_hid_parser_get_field(&parser, &page, &usage, &val);
            if (page == 0x09) { /* Button page */
                if (usage >= 1 && usage <= 3 && val != 0) {
                    buttons |= (uint8_t)(1u << (usage - 1));
                }
                parsed_any = true;
            } else if (page == 0x01) { /* Generic Desktop */
                if (usage == 0x30)      { dx = val; parsed_any = true; }
                else if (usage == 0x31) { dy = val; parsed_any = true; }
                else if (usage == 0x38) { wheel = val; parsed_any = true; }
            }
        }
    }

    /* Fallback for standard 3/4-byte Boot Mouse report if descriptor wasn't parsed */
    if (!parsed_any) {
        const uint8_t *b = report;
        uint16_t blen = report_len;
        if (from_ble && blen >= 4) {
            /* Skip prepended report_id byte */
            b++;
            blen--;
        }
        if (blen >= 3) {
            buttons = b[0] & 0x07u;
            dx = (int8_t)b[1];
            dy = (int8_t)b[2];
            if (blen >= 4) wheel = (int8_t)b[3];
        }
    }

    if (s_report_log_count < 5u) {
        s_report_log_count++;
        vos_log("BT", "rep#%u ble=%d desc=%u len=%u p=%d dx=%ld dy=%ld w=%ld b=%u",
                (unsigned)s_report_log_count, from_ble ? 1 : 0, (unsigned)desc_len, (unsigned)report_len,
                parsed_any ? 1 : 0, (long)dx, (long)dy, (long)wheel, (unsigned)buttons);
    }

    uint32_t irq = save_and_disable_interrupts();
    int32_t nx = (int32_t)s_acc_dx + dx;
    int32_t ny = (int32_t)s_acc_dy + dy;
    int32_t nw = (int32_t)s_acc_wheel + wheel;
    if (nx > 320) nx = 320;
    if (nx < -320) nx = -320;
    if (ny > 320) ny = 320;
    if (ny < -320) ny = -320;
    if (nw > 127) nw = 127;
    if (nw < -127) nw = -127;
    s_acc_dx = (int16_t)nx;
    s_acc_dy = (int16_t)ny;
    s_acc_wheel = (int8_t)nw;
    s_cur_buttons = buttons;
    s_has_delta = true;
    restore_interrupts(irq);
}

static void add_or_update_found(const bd_addr_t addr, uint8_t addr_type, bool is_classic,
                                const char *name, int8_t rssi) {
    for (int i = 0; i < s_found_count; i++) {
        if (memcmp(s_found[i].addr, addr, 6) == 0 && s_found[i].is_classic == is_classic) {
            s_found[i].rssi = rssi;
            if (name && name[0]) {
                snprintf(s_found[i].name, sizeof(s_found[i].name), "%s", name);
            }
            return;
        }
    }
    if (s_found_count >= VOS_BT_MAX_FOUND) return;

    vos_bt_dev_t *d = &s_found[s_found_count++];
    memset(d, 0, sizeof(*d));
    memcpy(d->addr, addr, 6);
    d->addr_type = addr_type;
    d->is_classic = is_classic;
    d->rssi = rssi;
    if (name && name[0]) {
        snprintf(d->name, sizeof(d->name), "%s", name);
    } else {
        snprintf(d->name, sizeof(d->name), "%s %02X:%02X", is_classic ? "BT" : "BLE", addr[4], addr[5]);
    }
}

static bool extract_ble_adv_info(const uint8_t *ad_data, uint8_t ad_len,
                                 char *name_out, size_t name_sz) {
    ad_context_t ctx;
    bool is_hid = false;
    name_out[0] = '\0';

    for (ad_iterator_init(&ctx, ad_len, ad_data); ad_iterator_has_more(&ctx); ad_iterator_next(&ctx)) {
        uint8_t type = ad_iterator_get_data_type(&ctx);
        uint8_t len  = ad_iterator_get_data_len(&ctx);
        const uint8_t *data = ad_iterator_get_data(&ctx);

        if (type == BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME ||
            type == BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME) {
            size_t copy = len < (name_sz - 1) ? len : (name_sz - 1);
            memcpy(name_out, data, copy);
            name_out[copy] = '\0';
        } else if (type == BLUETOOTH_DATA_TYPE_INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS ||
                   type == BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS) {
            for (int i = 0; i + 1 < len; i += 2) {
                uint16_t uuid = little_endian_read_16(data, i);
                if (uuid == ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE) is_hid = true;
            }
        } else if (type == BLUETOOTH_DATA_TYPE_APPEARANCE && len >= 2) {
            uint16_t app = little_endian_read_16(data, 0);
            /* 0x03C0 = Generic HID, 0x03C2 = Mouse */
            if ((app & 0xFFC0u) == 0x03C0u) is_hid = true;
        }
    }
    return is_hid;
}

static void start_connect_target(void);
static void schedule_auto_reconnect(uint32_t delay_ms);

static void on_reconn_timer(btstack_timer_source_t *ts) {
    (void)ts;
    if (!s_bt_ready || !s_auto_reconnect || !s_has_bonded) return;
    if (s_state != VOS_BT_IDLE) return;
    /* Never starve CYW43439 shared 2.4GHz radio during FTP or active Wi-Fi join/scan */
    vos_wifi_state_t ws = vos_net_wifi_state();
    if (s_wifi_priority || ws == VOS_WIFI_CONNECTING || ws == VOS_WIFI_SCANNING) {
        schedule_auto_reconnect(3000);
        return;
    }
    s_target = s_bonded;
    s_bg_reconnect_attempt = true;
    start_connect_target();
}

static void schedule_auto_reconnect(uint32_t delay_ms) {
    if (!s_auto_reconnect || !s_has_bonded) return;
    btstack_run_loop_remove_timer(&s_reconn_timer);
    btstack_run_loop_set_timer(&s_reconn_timer, delay_ms);
    btstack_run_loop_set_timer_handler(&s_reconn_timer, &on_reconn_timer);
    btstack_run_loop_add_timer(&s_reconn_timer);
}

static void on_conn_timeout(btstack_timer_source_t *ts) {
    (void)ts;
    if (s_state == VOS_BT_CONNECTING) {
        if (!s_target.is_classic) {
            gap_connect_cancel();
        }
        s_state = VOS_BT_IDLE;
        snprintf(s_status_txt, sizeof(s_status_txt), s_auto_reconnect ? "Waiting for mouse..." : "Connect timeout");
        /* Leave 5.5s of clean Wi-Fi airtime before next short BLE reconnect probe */
        schedule_auto_reconnect(5500);
    }
}

static void start_connect_target(void) {
    s_state = VOS_BT_CONNECTING;
    snprintf(s_status_txt, sizeof(s_status_txt), "Connecting...");

    /* Short 2.5s probe for background auto-reconnect so Wi-Fi stays fast;
     * full 12s timeout for explicit user-initiated pairing/connect. */
    uint32_t timeout_ms = s_bg_reconnect_attempt ? 2500u : 12000u;
    s_bg_reconnect_attempt = false;

    btstack_run_loop_remove_timer(&s_conn_timer);
    btstack_run_loop_set_timer(&s_conn_timer, timeout_ms);
    btstack_run_loop_set_timer_handler(&s_conn_timer, &on_conn_timeout);
    btstack_run_loop_add_timer(&s_conn_timer);

    if (s_target.is_classic) {
        uint8_t st = hid_host_connect(s_target.addr, HID_PROTOCOL_MODE_REPORT, &s_classic_hid_cid);
        if (st != ERROR_CODE_SUCCESS) {
            btstack_run_loop_remove_timer(&s_conn_timer);
            s_state = VOS_BT_IDLE;
            snprintf(s_status_txt, sizeof(s_status_txt), "HID err 0x%02X", st);
        }
    } else {
        gap_connect(s_target.addr, (bd_addr_type_t)s_target.addr_type);
    }
}

/* BLE HIDS client callback */
static void handle_hids_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    /* NOTE: BTstack hids_client.c dispatches GATTSERVICE_SUBEVENT_HID_REPORT
     * with packet_type == HCI_EVENT_GATTSERVICE_META instead of HCI_EVENT_PACKET.
     * Therefore do NOT filter on packet_type == HCI_EVENT_PACKET here. */
    (void)packet_type; (void)channel; (void)size;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) {
        return;
    }
    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {
        case GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED: {
            uint8_t st = gattservice_subevent_hid_service_connected_get_status(packet);
            btstack_run_loop_remove_timer(&s_conn_timer);
            if (st == ERROR_CODE_SUCCESS) {
                s_state = VOS_BT_CONNECTED;
                s_auto_reconnect = true;
                s_report_log_count = 0;
                save_bonded_mouse(&s_target);
                snprintf(s_status_txt, sizeof(s_status_txt), "BLE: %.24s", s_target.name);
                vos_log("BT", "BLE HIDS connected '%s' desc=%uB",
                        s_target.name,
                        (unsigned)hids_client_descriptor_storage_get_descriptor_len(s_hids_cid, 0));
            } else {
                s_state = VOS_BT_IDLE;
                snprintf(s_status_txt, sizeof(s_status_txt), "HIDS err 0x%02X", st);
                vos_log("BT", "HIDS err 0x%02X", st);
                if (s_le_handle != HCI_CON_HANDLE_INVALID) {
                    gap_disconnect(s_le_handle);
                }
                schedule_auto_reconnect(3000);
            }
            break;
        }
        case GATTSERVICE_SUBEVENT_HID_SERVICE_DISCONNECTED:
            s_hids_cid = 0;
            s_state = VOS_BT_IDLE;
            snprintf(s_status_txt, sizeof(s_status_txt), "Mouse disconnected");
            schedule_auto_reconnect(2000);
            break;

        case GATTSERVICE_SUBEVENT_HID_REPORT: {
            uint8_t idx = gattservice_subevent_hid_report_get_service_index(packet);
            const uint8_t *rep = gattservice_subevent_hid_report_get_report(packet);
            uint16_t rlen = gattservice_subevent_hid_report_get_report_len(packet);
            parse_hid_mouse_report(
                hids_client_descriptor_storage_get_descriptor_data(s_hids_cid, idx),
                hids_client_descriptor_storage_get_descriptor_len(s_hids_cid, idx),
                rep, rlen, true
            );
            break;
        }
        default:
            break;
    }
}

/* Classic HID Host callback */
static void handle_classic_hid_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)packet_type; (void)channel; (void)size;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_HID_META) {
        return;
    }
    switch (hci_event_hid_meta_get_subevent_code(packet)) {
        case HID_SUBEVENT_INCOMING_CONNECTION:
            hid_host_accept_connection(hid_subevent_incoming_connection_get_hid_cid(packet), HID_PROTOCOL_MODE_REPORT);
            break;

        case HID_SUBEVENT_CONNECTION_OPENED: {
            uint8_t st = hid_subevent_connection_opened_get_status(packet);
            btstack_run_loop_remove_timer(&s_conn_timer);
            if (st == ERROR_CODE_SUCCESS) {
                s_classic_hid_cid = hid_subevent_connection_opened_get_hid_cid(packet);
                s_state = VOS_BT_CONNECTED;
                s_report_log_count = 0;
                save_bonded_mouse(&s_target);
                snprintf(s_status_txt, sizeof(s_status_txt), "BT: %.24s", s_target.name);
            } else {
                s_classic_hid_cid = 0;
                s_state = VOS_BT_IDLE;
                snprintf(s_status_txt, sizeof(s_status_txt), "BT err 0x%02X", st);
            }
            break;
        }
        case HID_SUBEVENT_CONNECTION_CLOSED:
            s_classic_hid_cid = 0;
            s_state = VOS_BT_IDLE;
            snprintf(s_status_txt, sizeof(s_status_txt), "Mouse disconnected");
            break;

        case HID_SUBEVENT_REPORT: {
            const uint8_t *rep = hid_subevent_report_get_report(packet);
            uint16_t rlen = hid_subevent_report_get_report_len(packet);
            if (rlen > 1 && rep[0] == 0xA1u) {
                rep++;
                rlen--;
            }
            parse_hid_mouse_report(
                hid_descriptor_storage_get_descriptor_data(s_classic_hid_cid),
                hid_descriptor_storage_get_descriptor_len(s_classic_hid_cid),
                rep, rlen, false
            );
            break;
        }
        default:
            break;
    }
}

/* BLE Security Manager handler */
static void handle_sm_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel; (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;

    bool start_hids = false;
    switch (hci_event_packet_get_type(packet)) {
        case SM_EVENT_JUST_WORKS_REQUEST:
            sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
            break;
        case SM_EVENT_NUMERIC_COMPARISON_REQUEST:
            sm_numeric_comparison_confirm(sm_event_numeric_comparison_request_get_handle(packet));
            break;
        case SM_EVENT_PAIRING_COMPLETE:
            if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
                ensure_psram_writable();
                start_hids = true;
            } else {
                btstack_run_loop_remove_timer(&s_conn_timer);
                s_state = VOS_BT_IDLE;
                snprintf(s_status_txt, sizeof(s_status_txt), "Pair failed");
            }
            break;
        case SM_EVENT_REENCRYPTION_COMPLETE: {
            uint8_t st = sm_event_reencryption_complete_get_status(packet);
            vos_log("BT", "SM re-enc status=0x%02X", st);
            if (st == ERROR_CODE_SUCCESS) {
                start_hids = true;
            } else {
                btstack_run_loop_remove_timer(&s_conn_timer);
                s_state = VOS_BT_IDLE;
                snprintf(s_status_txt, sizeof(s_status_txt), "Re-enc failed");
                if (s_le_handle != HCI_CON_HANDLE_INVALID) {
                    gap_disconnect(s_le_handle);
                }
            }
            break;
        }
        default:
            break;
    }

    if (start_hids && s_le_handle != HCI_CON_HANDLE_INVALID) {
        hids_client_connect(s_le_handle, handle_hids_event, HID_PROTOCOL_MODE_REPORT, &s_hids_cid);
    }
}

/* Core HCI/GAP handler */
static void handle_hci_event(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel; (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                s_bt_ready = true;
                s_state = VOS_BT_IDLE;
                load_bonded_mouse();
                vos_log("BT", "HCI ready (bonded=%d name='%s')", s_has_bonded ? 1 : 0,
                        s_has_bonded ? s_bonded.name : "");
                if (s_has_bonded) {
                    s_auto_reconnect = true;
                    s_target = s_bonded;
                    snprintf(s_status_txt, sizeof(s_status_txt), "Waiting for mouse...");
                    /* Give boot Wi-Fi join + NTP 4.5s of clean radio airtime first */
                    schedule_auto_reconnect(4500);
                } else {
                    snprintf(s_status_txt, sizeof(s_status_txt), "Ready (unpaired)");
                }
            }
            break;

        case GAP_EVENT_ADVERTISING_REPORT: {
            if (s_state != VOS_BT_SCANNING) break;
            const uint8_t *ad = gap_event_advertising_report_get_data(packet);
            uint8_t ad_len = gap_event_advertising_report_get_data_length(packet);
            char name[32];
            if (!extract_ble_adv_info(ad, ad_len, name, sizeof(name))) break;

            bd_addr_t addr;
            gap_event_advertising_report_get_address(packet, addr);
            uint8_t atype = gap_event_advertising_report_get_address_type(packet);
            int8_t rssi = (int8_t)gap_event_advertising_report_get_rssi(packet);
            add_or_update_found(addr, atype, false, name, rssi);
            break;
        }

        case GAP_EVENT_INQUIRY_RESULT: {
            if (s_state != VOS_BT_SCANNING) break;
            uint32_t cod = gap_event_inquiry_result_get_class_of_device(packet);
            /* Major Device Class = Peripheral (0x0500) */
            if ((cod & 0x1F00u) != 0x0500u) break;

            bd_addr_t addr;
            gap_event_inquiry_result_get_bd_addr(packet, addr);
            char name[32] = "";
            if (gap_event_inquiry_result_get_name_available(packet)) {
                uint8_t nlen = gap_event_inquiry_result_get_name_len(packet);
                if (nlen >= sizeof(name)) nlen = sizeof(name) - 1;
                memcpy(name, gap_event_inquiry_result_get_name(packet), nlen);
                name[nlen] = '\0';
            }
            int8_t rssi = gap_event_inquiry_result_get_rssi_available(packet)
                          ? (int8_t)gap_event_inquiry_result_get_rssi(packet) : -60;
            add_or_update_found(addr, 0, true, name, rssi);
            break;
        }

        case GAP_EVENT_INQUIRY_COMPLETE:
            if (s_state == VOS_BT_SCANNING) {
                /* Keep BLE scan active until user stops or connects */
            }
            break;

        case HCI_EVENT_META_GAP:
            if (hci_event_gap_meta_get_subevent_code(packet) == GAP_SUBEVENT_LE_CONNECTION_COMPLETE) {
                uint8_t st = gap_subevent_le_connection_complete_get_status(packet);
                if (st == ERROR_CODE_SUCCESS) {
                    s_le_handle = gap_subevent_le_connection_complete_get_connection_handle(packet);
                    snprintf(s_status_txt, sizeof(s_status_txt), "Pairing BLE...");
                    sm_request_pairing(s_le_handle);
                } else {
                    btstack_run_loop_remove_timer(&s_conn_timer);
                    s_state = VOS_BT_IDLE;
                    snprintf(s_status_txt, sizeof(s_status_txt), "LE err 0x%02X", st);
                }
            }
            break;

        case HCI_EVENT_DISCONNECTION_COMPLETE:
            if (hci_event_disconnection_complete_get_connection_handle(packet) == s_le_handle) {
                uint8_t reason = hci_event_disconnection_complete_get_reason(packet);
                vos_log("BT", "LE disconnected reason=0x%02X", reason);
                s_le_handle = HCI_CON_HANDLE_INVALID;
                s_hids_cid = 0;
                s_state = VOS_BT_IDLE;
                if (s_wifi_priority) {
                    snprintf(s_status_txt, sizeof(s_status_txt), "Paused (Wi-Fi FTP)");
                } else {
                    snprintf(s_status_txt, sizeof(s_status_txt), s_auto_reconnect ? "Waiting for mouse..." : "Mouse disconnected");
                    schedule_auto_reconnect(2000);
                }
            }
            break;

        default:
            break;
    }
}

/* --------------------------------------------------------------------------
 * Public vos_bt_mouse interface (thread-safe via cyw43_arch_lwip_begin / lock)
 * -------------------------------------------------------------------------- */
bool vos_bt_mouse_init(void) {
    if (cyw43_arch_init() != 0) {
        s_state = VOS_BT_OFF;
        snprintf(s_status_txt, sizeof(s_status_txt), "CYW43 init failed");
        return false;
    }

    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    l2cap_init();
    sm_init();
    sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    sm_set_authentication_requirements(SM_AUTHREQ_BONDING);

    gatt_client_init();
    hids_client_init(s_ble_desc_storage, sizeof(s_ble_desc_storage));

    hid_host_init(s_classic_desc_storage, sizeof(s_classic_desc_storage));
    hid_host_register_packet_handler(handle_classic_hid_event);

    gap_set_bondable_mode(1);
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);

    s_hci_reg.callback = &handle_hci_event;
    hci_add_event_handler(&s_hci_reg);

    s_sm_reg.callback = &handle_sm_event;
    sm_add_event_handler(&s_sm_reg);

    hci_power_control(HCI_POWER_ON);

    async_context_release_lock(ctx);
    return true;
}

void vos_bt_mouse_start_scan(void) {
    if (!s_bt_ready) return;
    /* ADR-0001 coexistence: do not overlap active Wi-Fi scan with BT scan */
    if (vos_net_wifi_state() == VOS_WIFI_SCANNING) {
        snprintf(s_status_txt, sizeof(s_status_txt), "Wait WiFi scan...");
        return;
    }
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    s_auto_reconnect = false;
    btstack_run_loop_remove_timer(&s_reconn_timer);
    s_found_count = 0;
    s_state = VOS_BT_SCANNING;
    snprintf(s_status_txt, sizeof(s_status_txt), "Scanning BLE+BT...");

    /* Active BLE scan for HID advertisements + Classic inquiry */
    gap_set_scan_parameters(1, 48, 48);
    gap_start_scan();
    gap_inquiry_start(8);

    async_context_release_lock(ctx);
}

void vos_bt_mouse_stop_scan(void) {
    if (!s_bt_ready) return;
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    gap_stop_scan();
    gap_inquiry_stop();
    if (s_state == VOS_BT_SCANNING) {
        s_state = VOS_BT_IDLE;
        snprintf(s_status_txt, sizeof(s_status_txt), "Scan stopped");
    }

    async_context_release_lock(ctx);
}

void vos_bt_mouse_set_wifi_priority(bool pause_search) {
    if (!s_bt_ready) {
        s_wifi_priority = pause_search;
        return;
    }
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    s_wifi_priority = pause_search;
    if (pause_search) {
        /* Give CYW43439 100% of the shared 2.4 GHz radio to Wi-Fi FTP */
        btstack_run_loop_remove_timer(&s_reconn_timer);
        btstack_run_loop_remove_timer(&s_conn_timer);
        if (s_state == VOS_BT_SCANNING) {
            gap_stop_scan();
            gap_inquiry_stop();
        } else if (s_state == VOS_BT_CONNECTING && !s_target.is_classic) {
            gap_connect_cancel();
        }
        if (s_le_handle != HCI_CON_HANDLE_INVALID) {
            gap_disconnect(s_le_handle);
        }
        if (s_classic_hid_cid != 0) {
            hid_host_disconnect(s_classic_hid_cid);
        }
        s_state = VOS_BT_IDLE;
        snprintf(s_status_txt, sizeof(s_status_txt), "Paused (Wi-Fi FTP)");
        vos_log("BT", "Paused BT radio for Wi-Fi FTP");
    } else if (s_auto_reconnect && s_has_bonded && s_state == VOS_BT_IDLE) {
        vos_log("BT", "Resuming BT after Wi-Fi FTP");
        schedule_auto_reconnect(1500);
    }

    async_context_release_lock(ctx);
}

int vos_bt_mouse_get_found(vos_bt_dev_t *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);
    int n = s_found_count < max_count ? s_found_count : max_count;
    memcpy(out, s_found, (size_t)n * sizeof(vos_bt_dev_t));
    async_context_release_lock(ctx);
    return n;
}

bool vos_bt_mouse_connect(int found_index) {
    if (!s_bt_ready) return false;
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    if (found_index < 0 || found_index >= s_found_count) {
        async_context_release_lock(ctx);
        return false;
    }

    gap_stop_scan();
    gap_inquiry_stop();

    const vos_bt_dev_t *d = &s_found[found_index];
    memset(&s_target, 0, sizeof(s_target));
    memcpy(s_target.addr, d->addr, 6);
    s_target.addr_type = d->addr_type;
    s_target.is_classic = d->is_classic ? 1u : 0u;
    snprintf(s_target.name, sizeof(s_target.name), "%s", d->name);

    start_connect_target();

    async_context_release_lock(ctx);
    return true;
}

void vos_bt_mouse_disconnect(void) {
    if (!s_bt_ready) return;
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    s_auto_reconnect = false;
    btstack_run_loop_remove_timer(&s_reconn_timer);
    if (s_le_handle != HCI_CON_HANDLE_INVALID) {
        gap_disconnect(s_le_handle);
    }
    if (s_classic_hid_cid != 0) {
        hid_host_disconnect(s_classic_hid_cid);
    }
    s_state = VOS_BT_IDLE;
    snprintf(s_status_txt, sizeof(s_status_txt), "Disconnected");

    async_context_release_lock(ctx);
}

void vos_bt_mouse_forget(void) {
    if (!s_bt_ready) return;
    async_context_t *ctx = cyw43_arch_async_context();
    async_context_acquire_lock_blocking(ctx);

    s_auto_reconnect = false;
    btstack_run_loop_remove_timer(&s_reconn_timer);
    gap_stop_scan();
    gap_inquiry_stop();
    if (s_le_handle != HCI_CON_HANDLE_INVALID) gap_disconnect(s_le_handle);
    if (s_classic_hid_cid != 0) hid_host_disconnect(s_classic_hid_cid);

    if (s_has_bonded) {
        gap_drop_link_key_for_bd_addr(s_bonded.addr);
        le_device_db_remove(0);
    }
    btstack_tlv_get_instance(&s_tlv_impl, &s_tlv_ctx);
    if (s_tlv_impl) {
        s_tlv_impl->delete_tag(s_tlv_ctx, TLV_TAG_VOSM);
        ensure_psram_writable();
    }

    s_has_bonded = false;
    memset(&s_bonded, 0, sizeof(s_bonded));
    s_state = VOS_BT_IDLE;
    snprintf(s_status_txt, sizeof(s_status_txt), "Bond cleared");

    async_context_release_lock(ctx);
}

vos_bt_state_t vos_bt_mouse_state(void) {
    return s_state;
}

const char *vos_bt_mouse_status_text(void) {
    return s_status_txt;
}

bool vos_bt_mouse_bonded_info(char *name_out, size_t name_sz, char *addr_out, size_t addr_sz) {
    if (!s_has_bonded) return false;
    if (name_out && name_sz) snprintf(name_out, name_sz, "%s", s_bonded.name);
    if (addr_out && addr_sz) {
        snprintf(addr_out, addr_sz, "%02X:%02X:%02X:%02X:%02X:%02X",
                 s_bonded.addr[0], s_bonded.addr[1], s_bonded.addr[2],
                 s_bonded.addr[3], s_bonded.addr[4], s_bonded.addr[5]);
    }
    return true;
}

bool vos_bt_mouse_poll_delta(int16_t *dx, int16_t *dy, int8_t *wheel, uint8_t *buttons) {
    if (!s_has_delta) return false;
    uint32_t irq = save_and_disable_interrupts();
    if (dx) *dx = s_acc_dx;
    if (dy) *dy = s_acc_dy;
    if (wheel) *wheel = s_acc_wheel;
    if (buttons) *buttons = s_cur_buttons;
    s_acc_dx = 0;
    s_acc_dy = 0;
    s_acc_wheel = 0;
    s_has_delta = false;
    restore_interrupts(irq);
    return true;
}
