#include "core/vos_bt_mouse.h"

#include <stdio.h>
#include <string.h>

static vos_bt_state_t s_state = VOS_BT_IDLE;
static bool s_has_bonded = false;
static char s_bonded_name[32] = "";
static char s_bonded_addr[20] = "";
static vos_bt_dev_t s_found[2];
static int s_found_count = 0;

bool vos_bt_mouse_init(void) {
    s_state = VOS_BT_IDLE;
    s_found_count = 0;
    return true;
}

void vos_bt_mouse_start_scan(void) {
    s_state = VOS_BT_SCANNING;
    s_found_count = 2;
    memset(s_found, 0, sizeof(s_found));

    snprintf(s_found[0].name, sizeof(s_found[0].name), "Sim BLE Mouse");
    s_found[0].addr[0] = 0xAA; s_found[0].addr[5] = 0x01;
    s_found[0].is_classic = false;
    s_found[0].rssi = -48;

    snprintf(s_found[1].name, sizeof(s_found[1].name), "Sim Classic Mouse");
    s_found[1].addr[0] = 0xBB; s_found[1].addr[5] = 0x02;
    s_found[1].is_classic = true;
    s_found[1].rssi = -56;
}

void vos_bt_mouse_stop_scan(void) {
    if (s_state == VOS_BT_SCANNING) {
        s_state = s_has_bonded ? VOS_BT_CONNECTED : VOS_BT_IDLE;
    }
}

void vos_bt_mouse_set_wifi_priority(bool pause_search) {
    (void)pause_search;
}

int vos_bt_mouse_get_found(vos_bt_dev_t *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    int n = s_found_count < max_count ? s_found_count : max_count;
    memcpy(out, s_found, (size_t)n * sizeof(vos_bt_dev_t));
    return n;
}

bool vos_bt_mouse_connect(int found_index) {
    if (found_index < 0 || found_index >= s_found_count) return false;
    const vos_bt_dev_t *d = &s_found[found_index];
    snprintf(s_bonded_name, sizeof(s_bonded_name), "%s", d->name);
    snprintf(s_bonded_addr, sizeof(s_bonded_addr), "%02X:%02X:%02X:%02X:%02X:%02X",
             d->addr[0], d->addr[1], d->addr[2], d->addr[3], d->addr[4], d->addr[5]);
    s_has_bonded = true;
    s_state = VOS_BT_CONNECTED;
    return true;
}

void vos_bt_mouse_disconnect(void) {
    s_state = VOS_BT_IDLE;
}

void vos_bt_mouse_forget(void) {
    s_has_bonded = false;
    s_bonded_name[0] = '\0';
    s_bonded_addr[0] = '\0';
    s_state = VOS_BT_IDLE;
}

vos_bt_state_t vos_bt_mouse_state(void) {
    return s_state;
}

const char *vos_bt_mouse_status_text(void) {
    switch (s_state) {
        case VOS_BT_OFF:        return "BT Off";
        case VOS_BT_SCANNING:   return "Scanning...";
        case VOS_BT_CONNECTING: return "Connecting...";
        case VOS_BT_CONNECTED:  return "Connected (Sim)";
        case VOS_BT_IDLE:
        default:                return "Ready (Sim)";
    }
}

bool vos_bt_mouse_bonded_info(char *name_out, size_t name_sz, char *addr_out, size_t addr_sz) {
    if (!s_has_bonded) return false;
    if (name_out && name_sz) snprintf(name_out, name_sz, "%s", s_bonded_name);
    if (addr_out && addr_sz) snprintf(addr_out, addr_sz, "%s", s_bonded_addr);
    return true;
}

bool vos_bt_mouse_poll_delta(int16_t *dx, int16_t *dy, int8_t *wheel, uint8_t *buttons) {
    (void)dx; (void)dy; (void)wheel; (void)buttons;
    return false;
}
