#include "core/vos_net.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_log.h"
#include "hal/hal.h"

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/aon_timer.h"

#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define NTP_PORT        123u
#define NTP_PACKET_SIZE 48u
#define NTP_TIMEOUT_MS  6000u
#define WIFI_TIMEOUT_MS 20000u

static volatile vos_wifi_state_t s_wifi_state = VOS_WIFI_OFF;
static char s_wifi_status[40] = "Wi-Fi off";
static char s_ip_str[20] = "";

static vos_wifi_ap_t s_aps[VOS_WIFI_MAX_APS];
static int s_ap_count = 0;

static uint32_t s_connect_start_ms = 0;
static bool s_auto_ntp_pending = false;
static uint32_t s_auto_ntp_after_ms = 0;
static bool s_boot_wifi_pending = false;
static uint32_t s_boot_wifi_after_ms = 0;
static char s_boot_ssid[64] = "";
static char s_boot_pass[64] = "";

/* NTP + AON RTC state */
static volatile vos_ntp_state_t s_ntp_state = VOS_NTP_IDLE;
static char s_ntp_status[36] = "Not synced";
static char s_ntp_server[64] = "pool.ntp.org";
static int8_t s_tz_offset = 0;
static bool s_clock_24h = true;

static struct udp_pcb *s_ntp_pcb = NULL;
static ip_addr_t s_ntp_addr;
static uint32_t s_ntp_start_ms = 0;
static int s_ntp_retries_left = 0;
static bool s_ntp_manual = false;
static volatile bool s_time_synced = false;
static volatile int64_t s_sync_utc_base = 0;
static volatile uint32_t s_sync_ms_base = 0;

static int scan_result_cb(void *env, const cyw43_ev_scan_result_t *res) {
    (void)env;
    if (!res || res->ssid_len == 0) return 0;

    char ssid[33];
    size_t n = res->ssid_len < 32u ? (size_t)res->ssid_len : 32u;
    memcpy(ssid, res->ssid, n);
    ssid[n] = '\0';

    for (int i = 0; i < s_ap_count; i++) {
        if (strcmp(s_aps[i].ssid, ssid) == 0) {
            if ((int8_t)res->rssi > s_aps[i].rssi) {
                s_aps[i].rssi = (int8_t)res->rssi;
                s_aps[i].auth = (uint8_t)res->auth_mode;
            }
            return 0;
        }
    }

    if (s_ap_count < VOS_WIFI_MAX_APS) {
        vos_wifi_ap_t *ap = &s_aps[s_ap_count++];
        snprintf(ap->ssid, sizeof(ap->ssid), "%s", ssid);
        ap->rssi = (int8_t)res->rssi;
        ap->auth = (uint8_t)res->auth_mode;
    }
    return 0;
}

static void ntp_send_request_locked(const ip_addr_t *addr) {
    if (!s_ntp_pcb || !addr) return;
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, NTP_PACKET_SIZE, PBUF_RAM);
    if (!p) {
        s_ntp_state = VOS_NTP_ERROR;
        snprintf(s_ntp_status, sizeof(s_ntp_status), "NTP alloc err");
        return;
    }
    uint8_t *req = (uint8_t *)p->payload;
    memset(req, 0, NTP_PACKET_SIZE);
    req[0] = 0x1Bu; /* LI=0, VN=3, Mode=3 (Client) */
    err_t err = udp_sendto(s_ntp_pcb, p, addr, NTP_PORT);
    pbuf_free(p);
    if (err != ERR_OK) {
        s_ntp_state = VOS_NTP_ERROR;
        snprintf(s_ntp_status, sizeof(s_ntp_status), "NTP send err");
    } else {
        s_ntp_start_ms = hal_millis();
        snprintf(s_ntp_status, sizeof(s_ntp_status), "Waiting NTP...");
    }
}

static void ntp_recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                        const ip_addr_t *addr, u16_t port) {
    (void)arg; (void)pcb; (void)addr;
    if (!p) return;

    if (port == NTP_PORT && p->tot_len >= NTP_PACKET_SIZE) {
        uint8_t buf[NTP_PACKET_SIZE];
        pbuf_copy_partial(p, buf, NTP_PACKET_SIZE, 0);
        int64_t utc = 0;
        if (vos_ntp_parse_packet(buf, NTP_PACKET_SIZE, &utc)) {
            vos_time_set_utc_epoch(utc);
            s_ntp_state = VOS_NTP_SYNCED;
            s_ntp_retries_left = 0;
            vos_datetime_t dt;
            if (vos_time_get_local(&dt)) {
                snprintf(s_ntp_status, sizeof(s_ntp_status), "Synced %02d:%02d", dt.hour, dt.min);
            } else {
                snprintf(s_ntp_status, sizeof(s_ntp_status), "Synced OK");
            }
            vos_log("NTP", "Synced UTC=%lld -> %s", (long long)utc, s_ntp_status);
        }
    }
    pbuf_free(p);
}

static void ntp_dns_cb(const char *hostname, const ip_addr_t *ipaddr, void *arg) {
    (void)hostname; (void)arg;
    if (ipaddr) {
        s_ntp_addr = *ipaddr;
        vos_log("NTP", "DNS %s -> %s", hostname ? hostname : "", ip4addr_ntoa(ip_2_ip4(ipaddr)));
        ntp_send_request_locked(&s_ntp_addr);
    } else {
        /* Fallback directly to Cloudflare public NTP IPv4 (162.159.200.1) if DNS fails */
        IP4_ADDR(ip_2_ip4(&s_ntp_addr), 162, 159, 200, 1);
        snprintf(s_ntp_status, sizeof(s_ntp_status), "NTP fallback IP");
        vos_log("NTP", "DNS failed, using 162.159.200.1");
        ntp_send_request_locked(&s_ntp_addr);
    }
}

void vos_net_init(void) {
    /* CYW43439 is already initialized by vos_bt_mouse_init() */
    cyw43_arch_enable_sta_mode();
    s_wifi_state = VOS_WIFI_IDLE;
    snprintf(s_wifi_status, sizeof(s_wifi_status), "Disconnected");
    s_ip_str[0] = '\0';
    s_ap_count = 0;
}

void vos_net_start_scan(void) {
    if (s_wifi_state == VOS_WIFI_OFF) return;

    /* ADR-0001 coexistence: never overlap active Wi-Fi scan with BT scan */
    if (vos_bt_mouse_state() == VOS_BT_SCANNING) {
        vos_bt_mouse_stop_scan();
    }

    cyw43_arch_lwip_begin();
    if (!cyw43_wifi_scan_active(&cyw43_state)) {
        s_ap_count = 0;
        cyw43_wifi_scan_options_t opts = {0};
        int rc = cyw43_wifi_scan(&cyw43_state, &opts, NULL, scan_result_cb);
        if (rc == 0) {
            s_wifi_state = VOS_WIFI_SCANNING;
            snprintf(s_wifi_status, sizeof(s_wifi_status), "Scanning Wi-Fi...");
        } else {
            snprintf(s_wifi_status, sizeof(s_wifi_status), "Scan err (%d)", rc);
        }
    }
    cyw43_arch_lwip_end();
}

int vos_net_get_scan_results(vos_wifi_ap_t *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    cyw43_arch_lwip_begin();
    int n = s_ap_count < max_count ? s_ap_count : max_count;
    memcpy(out, s_aps, (size_t)n * sizeof(vos_wifi_ap_t));
    cyw43_arch_lwip_end();
    return n;
}

bool vos_net_connect(const char *ssid, const char *pass) {
    if (!ssid || !ssid[0] || s_wifi_state == VOS_WIFI_OFF) return false;

    /* If called during the first 1.5s of boot, defer slightly so CYW43439 BT HCI
     * finishes powering up cleanly before Wi-Fi STA join starts. */
    if (hal_millis() < 1500u) {
        snprintf(s_boot_ssid, sizeof(s_boot_ssid), "%s", ssid);
        snprintf(s_boot_pass, sizeof(s_boot_pass), "%s", pass ? pass : "");
        s_boot_wifi_pending = true;
        s_boot_wifi_after_ms = 1600u;
        snprintf(s_wifi_status, sizeof(s_wifi_status), "Auto-joining...");
        return true;
    }

    s_boot_wifi_pending = false;
    if (vos_bt_mouse_state() == VOS_BT_SCANNING) {
        vos_bt_mouse_stop_scan();
    }

    uint32_t auth = (pass && pass[0]) ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    vos_log("WIFI", "Joining '%s' (auth=%s)", ssid, (pass && pass[0]) ? "WPA2" : "OPEN");
    int rc = cyw43_arch_wifi_connect_async(ssid, (pass && pass[0]) ? pass : NULL, auth);
    if (rc != 0) {
        s_wifi_state = VOS_WIFI_ERROR;
        snprintf(s_wifi_status, sizeof(s_wifi_status), "Join err (%d)", rc);
        vos_log("WIFI", "connect_async err=%d", rc);
        return false;
    }

    s_wifi_state = VOS_WIFI_CONNECTING;
    s_connect_start_ms = hal_millis();
    s_ip_str[0] = '\0';
    s_auto_ntp_pending = true;
    snprintf(s_wifi_status, sizeof(s_wifi_status), "Joining %.18s", ssid);
    return true;
}

void vos_net_disconnect(void) {
    if (s_wifi_state == VOS_WIFI_OFF) return;
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    s_wifi_state = VOS_WIFI_IDLE;
    s_ip_str[0] = '\0';
    s_auto_ntp_pending = false;
    snprintf(s_wifi_status, sizeof(s_wifi_status), "Disconnected");
}

static void start_ntp_internal(bool manual) {
    if (s_wifi_state != VOS_WIFI_CONNECTED) {
        s_ntp_state = VOS_NTP_ERROR;
        snprintf(s_ntp_status, sizeof(s_ntp_status), "Need Wi-Fi");
        return;
    }

    s_ntp_manual = manual;
    s_ntp_state = VOS_NTP_SYNCING;
    s_ntp_start_ms = hal_millis();
    snprintf(s_ntp_status, sizeof(s_ntp_status), "Resolving NTP...");

    cyw43_arch_lwip_begin();
    if (!s_ntp_pcb) {
        s_ntp_pcb = udp_new_ip_type(IPADDR_TYPE_V4);
        if (s_ntp_pcb) {
            (void)udp_bind(s_ntp_pcb, IP_ADDR_ANY, 0);
            udp_recv(s_ntp_pcb, ntp_recv_cb, NULL);
        }
    }
    if (!s_ntp_pcb) {
        s_ntp_state = VOS_NTP_ERROR;
        snprintf(s_ntp_status, sizeof(s_ntp_status), "UDP init err");
        cyw43_arch_lwip_end();
        return;
    }

    if (s_ntp_retries_left == 0) {
        /* Final retry uses Cloudflare direct IPv4 NTP (162.159.200.1) bypassing DNS */
        IP4_ADDR(ip_2_ip4(&s_ntp_addr), 162, 159, 200, 1);
        ntp_send_request_locked(&s_ntp_addr);
    } else {
        const char *host = s_ntp_server[0] ? s_ntp_server : "pool.ntp.org";
        err_t err = dns_gethostbyname(host, &s_ntp_addr, ntp_dns_cb, NULL);
        if (err == ERR_OK) {
            ntp_send_request_locked(&s_ntp_addr);
        } else if (err != ERR_INPROGRESS) {
            IP4_ADDR(ip_2_ip4(&s_ntp_addr), 162, 159, 200, 1);
            ntp_send_request_locked(&s_ntp_addr);
        }
    }
    cyw43_arch_lwip_end();
}

bool vos_net_sync_ntp_now(void) {
    s_ntp_retries_left = 1;
    start_ntp_internal(true);
    return s_ntp_state == VOS_NTP_SYNCING;
}

void vos_net_poll(void) {
    if (s_wifi_state == VOS_WIFI_OFF) return;

    uint32_t now = hal_millis();

    if (s_boot_wifi_pending && now >= s_boot_wifi_after_ms) {
        s_boot_wifi_pending = false;
        (void)vos_net_connect(s_boot_ssid, s_boot_pass);
        return;
    }

    if (s_wifi_state == VOS_WIFI_SCANNING) {
        cyw43_arch_lwip_begin();
        bool active = cyw43_wifi_scan_active(&cyw43_state);
        cyw43_arch_lwip_end();
        if (!active) {
            int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
            if (st == CYW43_LINK_UP) {
                s_wifi_state = VOS_WIFI_CONNECTED;
                snprintf(s_wifi_status, sizeof(s_wifi_status), "IP %s", s_ip_str);
            } else {
                s_wifi_state = VOS_WIFI_IDLE;
                snprintf(s_wifi_status, sizeof(s_wifi_status), "Found %d nets", s_ap_count);
            }
        }
        return;
    }

    if (s_wifi_state == VOS_WIFI_CONNECTING) {
        int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (st == CYW43_LINK_UP) {
            s_wifi_state = VOS_WIFI_CONNECTED;
            cyw43_arch_lwip_begin();
            if (netif_default) {
                snprintf(s_ip_str, sizeof(s_ip_str), "%s", ip4addr_ntoa(netif_ip4_addr(netif_default)));
            }
            cyw43_arch_lwip_end();
            snprintf(s_wifi_status, sizeof(s_wifi_status), "IP %s", s_ip_str);
            vos_log("WIFI", "Connected IP=%s", s_ip_str);

            /* Schedule automatic NTP sync 700 ms after DHCP IP so ARP/DNS is ready */
            if (s_auto_ntp_pending) {
                s_auto_ntp_after_ms = now + 700u;
            }
        } else if (now - s_connect_start_ms > 2000u && st == CYW43_LINK_BADAUTH) {
            s_wifi_state = VOS_WIFI_ERROR;
            snprintf(s_wifi_status, sizeof(s_wifi_status), "Bad password");
            vos_log("WIFI", "BADAUTH");
        } else if (now - s_connect_start_ms > 2000u && st == CYW43_LINK_NONET) {
            s_wifi_state = VOS_WIFI_ERROR;
            snprintf(s_wifi_status, sizeof(s_wifi_status), "SSID not found");
            vos_log("WIFI", "NONET");
        } else if ((now - s_connect_start_ms > 2500u && st == CYW43_LINK_FAIL) ||
                   (now - s_connect_start_ms > WIFI_TIMEOUT_MS)) {
            s_wifi_state = VOS_WIFI_ERROR;
            snprintf(s_wifi_status, sizeof(s_wifi_status), "Connect failed");
            vos_log("WIFI", "FAIL/timeout (link_st=%d)", st);
        }
    } else if (s_wifi_state == VOS_WIFI_CONNECTED) {
        int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (st != CYW43_LINK_UP) {
            s_wifi_state = VOS_WIFI_IDLE;
            s_ip_str[0] = '\0';
            s_auto_ntp_pending = false;
            snprintf(s_wifi_status, sizeof(s_wifi_status), "Link lost");
        } else if (s_auto_ntp_pending && now >= s_auto_ntp_after_ms) {
            s_auto_ntp_pending = false;
            s_ntp_retries_left = 2;
            start_ntp_internal(false);
        }
    }

    /* NTP timeout & retry handling */
    if (s_ntp_state == VOS_NTP_SYNCING && (now - s_ntp_start_ms > NTP_TIMEOUT_MS)) {
        if (s_ntp_retries_left > 0) {
            s_ntp_retries_left--;
            vos_log("NTP", "Timeout, retrying (left=%d)", s_ntp_retries_left);
            start_ntp_internal(s_ntp_manual);
        } else {
            s_ntp_state = VOS_NTP_ERROR;
            snprintf(s_ntp_status, sizeof(s_ntp_status), "NTP timeout");
            vos_log("NTP", "Timed out");
        }
    }
}

vos_wifi_state_t vos_net_wifi_state(void) {
    return s_wifi_state;
}

const char *vos_net_status_text(void) {
    return s_wifi_status;
}

bool vos_net_get_ip(char *out, size_t out_size) {
    if (!out || out_size == 0 || s_ip_str[0] == '\0') return false;
    snprintf(out, out_size, "%s", s_ip_str);
    return true;
}

void vos_net_set_ntp_server(const char *host) {
    if (host && host[0]) {
        snprintf(s_ntp_server, sizeof(s_ntp_server), "%s", host);
    }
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
    s_sync_utc_base = epoch_sec;
    s_sync_ms_base = hal_millis();
    struct timespec ts;
    ts.tv_sec = (time_t)epoch_sec;
    ts.tv_nsec = 0;
    if (aon_timer_is_running()) {
        (void)aon_timer_set_time(&ts);
    } else {
        (void)aon_timer_start(&ts);
    }
    s_time_synced = true;
}

int64_t vos_time_utc_epoch(void) {
    if (!s_time_synced) return 0;
    if (aon_timer_is_running()) {
        struct timespec ts = {0, 0};
        if (aon_timer_get_time(&ts) && ts.tv_sec > 1700000000) {
            return (int64_t)ts.tv_sec;
        }
    }
    return s_sync_utc_base + (int64_t)((hal_millis() - s_sync_ms_base) / 1000u);
}

bool vos_time_get_local(vos_datetime_t *out) {
    if (!out || !vos_time_is_synced()) return false;
    int64_t local_sec = vos_time_utc_epoch() + (int64_t)s_tz_offset * 3600;
    vos_time_epoch_to_datetime(local_sec, out);
    return true;
}

uint32_t vos_time_fat_timestamp(void) {
    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        return vos_time_fat_timestamp_from_dt(&dt);
    }
    /* Fallback: 2026-01-01 00:00:00 */
    return ((2026u - 1980u) << 25) | (1u << 21) | (1u << 16);
}
