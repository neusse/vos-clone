#include "core/vos_net.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static vos_wifi_state_t s_wifi_state = VOS_WIFI_IDLE;
static char s_wifi_status[40] = "Sim Wi-Fi ready";
static char s_ip[20] = "";

static vos_ntp_state_t s_ntp_state = VOS_NTP_IDLE;
static char s_ntp_status[36] = "Not synced";
static char s_ntp_server[64] = "pool.ntp.org";
static int8_t s_tz_offset = 0;
static bool s_clock_24h = true;

static bool s_time_synced = false;
static int64_t s_epoch_offset = 0; /* Difference from host time(NULL) */

static vos_wifi_ap_t s_sim_aps[3] = {
    { "Home-WiFi-2.4G", -46, 1 },
    { "PicoCalc-Lab",   -58, 1 },
    { "Cafe-Guest",     -74, 0 }
};
static int s_sim_ap_count = 0;

void vos_net_init(void) {
    s_wifi_state = VOS_WIFI_IDLE;
    snprintf(s_wifi_status, sizeof(s_wifi_status), "Disconnected");
    s_ip[0] = '\0';
}

void vos_net_poll(void) {
    /* Simulator completes scan/connect/NTP synchronously */
}

void vos_net_start_scan(void) {
    s_sim_ap_count = 3;
    if (s_wifi_state != VOS_WIFI_CONNECTED) {
        s_wifi_state = VOS_WIFI_IDLE;
        snprintf(s_wifi_status, sizeof(s_wifi_status), "Found 3 nets (sim)");
    }
}

int vos_net_get_scan_results(vos_wifi_ap_t *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    int n = s_sim_ap_count < max_count ? s_sim_ap_count : max_count;
    memcpy(out, s_sim_aps, (size_t)n * sizeof(vos_wifi_ap_t));
    return n;
}

bool vos_net_connect(const char *ssid, const char *pass) {
    (void)pass;
    if (!ssid || !ssid[0]) return false;
    s_wifi_state = VOS_WIFI_CONNECTED;
    snprintf(s_ip, sizeof(s_ip), "192.168.1.42");
    snprintf(s_wifi_status, sizeof(s_wifi_status), "IP %s (sim)", s_ip);
    /* Auto-sync RTC via host clock on connect */
    (void)vos_net_sync_ntp_now();
    return true;
}

void vos_net_disconnect(void) {
    s_wifi_state = VOS_WIFI_IDLE;
    s_ip[0] = '\0';
    snprintf(s_wifi_status, sizeof(s_wifi_status), "Disconnected");
}

vos_wifi_state_t vos_net_wifi_state(void) {
    return s_wifi_state;
}

const char *vos_net_status_text(void) {
    return s_wifi_status;
}

bool vos_net_get_ip(char *out, size_t out_size) {
    if (!out || out_size == 0 || !s_ip[0]) return false;
    snprintf(out, out_size, "%s", s_ip);
    return true;
}

void vos_net_set_ntp_server(const char *host) {
    if (host && host[0]) snprintf(s_ntp_server, sizeof(s_ntp_server), "%s", host);
}

const char *vos_net_get_ntp_server(void) {
    return s_ntp_server;
}

void vos_net_set_tz_offset(int8_t hours) {
    if (hours < -12) hours = -12;
    if (hours > 14) hours = 14;
    s_tz_offset = hours;
}

int8_t vos_net_get_tz_offset(void) {
    return s_tz_offset;
}

void vos_net_set_clock_24h(bool use_24h) {
    s_clock_24h = use_24h;
}

bool vos_net_get_clock_24h(void) {
    return s_clock_24h;
}

bool vos_net_sync_ntp_now(void) {
    vos_time_set_utc_epoch((int64_t)time(NULL));
    s_ntp_state = VOS_NTP_SYNCED;
    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        snprintf(s_ntp_status, sizeof(s_ntp_status), "Synced %02d:%02d", dt.hour, dt.min);
    } else {
        snprintf(s_ntp_status, sizeof(s_ntp_status), "Synced OK");
    }
    return true;
}

vos_ntp_state_t vos_net_ntp_state(void) {
    return s_ntp_state;
}

const char *vos_net_ntp_status_text(void) {
    return s_ntp_status;
}

bool vos_time_is_synced(void) {
    return s_time_synced;
}

void vos_time_set_utc_epoch(int64_t epoch_sec) {
    s_epoch_offset = epoch_sec - (int64_t)time(NULL);
    s_time_synced = true;
}

int64_t vos_time_utc_epoch(void) {
    if (!s_time_synced) return 0;
    return (int64_t)time(NULL) + s_epoch_offset;
}

bool vos_time_get_local(vos_datetime_t *out) {
    if (!out || !s_time_synced) return false;
    vos_time_epoch_to_datetime(vos_time_utc_epoch() + (int64_t)s_tz_offset * 3600, out);
    return true;
}

uint32_t vos_time_fat_timestamp(void) {
    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        return vos_time_fat_timestamp_from_dt(&dt);
    }
    return ((2026u - 1980u) << 25) | (1u << 21) | (1u << 16);
}
