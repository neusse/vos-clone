#ifndef VOS_BT_MOUSE_H
#define VOS_BT_MOUSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOS_BT_MAX_FOUND 8

typedef enum {
    VOS_BT_OFF = 0,
    VOS_BT_IDLE,
    VOS_BT_SCANNING,
    VOS_BT_CONNECTING,
    VOS_BT_CONNECTED
} vos_bt_state_t;

typedef struct {
    char name[32];
    uint8_t addr[6];
    uint8_t addr_type;   /* BLE addr type (0=public, 1=random); 0 for Classic */
    bool is_classic;     /* false = BLE HOGP, true = Classic BT HID */
    int8_t rssi;
} vos_bt_dev_t;

/* Lifecycle */
bool vos_bt_mouse_init(void);

/* Discovery & binding */
void vos_bt_mouse_start_scan(void);
void vos_bt_mouse_stop_scan(void);
void vos_bt_mouse_set_wifi_priority(bool pause_search);
int  vos_bt_mouse_get_found(vos_bt_dev_t *out, int max_count);
bool vos_bt_mouse_connect(int found_index);
void vos_bt_mouse_disconnect(void);
void vos_bt_mouse_forget(void);

/* Status */
vos_bt_state_t vos_bt_mouse_state(void);
const char    *vos_bt_mouse_status_text(void);
bool           vos_bt_mouse_bonded_info(char *name_out, size_t name_sz, char *addr_out, size_t addr_sz);

/* Poll accumulated pointer deltas and current button mask (bit0=L, bit1=R, bit2=M) */
bool vos_bt_mouse_poll_delta(int16_t *dx, int16_t *dy, int8_t *wheel, uint8_t *buttons);

#endif /* VOS_BT_MOUSE_H */
