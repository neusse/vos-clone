#ifndef VOS_NET_H
#define VOS_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOS_WIFI_MAX_APS 12

typedef enum {
    VOS_WIFI_OFF = 0,
    VOS_WIFI_IDLE,
    VOS_WIFI_SCANNING,
    VOS_WIFI_CONNECTING,
    VOS_WIFI_CONNECTED,
    VOS_WIFI_ERROR
} vos_wifi_state_t;

typedef enum {
    VOS_NTP_IDLE = 0,
    VOS_NTP_SYNCING,
    VOS_NTP_SYNCED,
    VOS_NTP_ERROR
} vos_ntp_state_t;

typedef struct {
    char   ssid[33];
    int8_t rssi;
    uint8_t auth; /* 0 = open, non-zero = WPA/WPA2 */
} vos_wifi_ap_t;

typedef struct {
    int year;   /* e.g. 2026 */
    int month;  /* 1..12 */
    int day;    /* 1..31 */
    int hour;   /* 0..23 */
    int min;    /* 0..59 */
    int sec;    /* 0..59 */
    int wday;   /* 0=Sun..6=Sat */
} vos_datetime_t;

/* Lifecycle & main-loop non-blocking state machine */
void vos_net_init(void);
void vos_net_poll(void);

/* Wi-Fi control (non-blocking) */
void vos_net_start_scan(void);
int  vos_net_get_scan_results(vos_wifi_ap_t *out, int max_count);
bool vos_net_connect(const char *ssid, const char *pass);
void vos_net_disconnect(void);
vos_wifi_state_t vos_net_wifi_state(void);
const char      *vos_net_status_text(void);
bool             vos_net_get_ip(char *out, size_t out_size);

/* NTP & Timezone settings */
void   vos_net_set_ntp_server(const char *host);
const char *vos_net_get_ntp_server(void);
void   vos_net_set_tz_offset(int8_t hours);
int8_t vos_net_get_tz_offset(void);
void   vos_net_set_clock_24h(bool use_24h);
bool   vos_net_get_clock_24h(void);

/* Manual or automatic NTP sync -> sets RP2350 hardware AON RTC */
bool            vos_net_sync_ntp_now(void);
vos_ntp_state_t vos_net_ntp_state(void);
const char     *vos_net_ntp_status_text(void);

/* Hardware RTC / AON Clock access */
bool     vos_time_is_synced(void);
int64_t  vos_time_utc_epoch(void);
void     vos_time_set_utc_epoch(int64_t epoch_sec);
bool     vos_time_get_local(vos_datetime_t *out);
uint32_t vos_time_fat_timestamp(void);

/* Pure portable helpers (unit-tested on host) */
void     vos_time_epoch_to_datetime(int64_t epoch_sec, vos_datetime_t *out);
uint32_t vos_time_fat_timestamp_from_dt(const vos_datetime_t *dt);
bool     vos_ntp_parse_packet(const uint8_t *pkt, size_t len, int64_t *out_utc_epoch);

#endif /* VOS_NET_H */
