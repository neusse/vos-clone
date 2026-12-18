#include "core/vos_ftp.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_log.h"
#include "core/vos_net.h"

#include "pico/cyw43_arch.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/tcp.h"

#include <stdio.h>
#include <string.h>

#define FTP_CTRL_PORT      21u
#define FTP_PASV_PORT_BASE 50001u
#define FTP_CTRL_RX_SZ     512u
#define FTP_CTRL_TX_SZ     512u
#define FTP_DATA_RX_SZ     4096u

typedef struct {
    bool running;
    uint16_t pasv_port_next;

    struct tcp_pcb *listen_pcb;
    struct tcp_pcb *ctrl_pcb;
    struct tcp_pcb *pending_ctrl_pcb;
    struct tcp_pcb *data_listen_pcb;
    struct tcp_pcb *data_pcb;

    vos_ftp_session_t *session;

    /* Lock-protected queues bridging lwIP async callbacks -> Core 0 vos_ftp_poll()
     * so FatFs SD I/O NEVER runs inside an lwIP callback/IRQ. */
    uint8_t ctrl_rx[FTP_CTRL_RX_SZ];
    size_t  ctrl_rx_len;
    bool    ctrl_closed_ev;

    uint8_t ctrl_tx[FTP_CTRL_TX_SZ];
    size_t  ctrl_tx_len;
    bool    ctrl_close_pending;

    uint8_t data_rx[FTP_DATA_RX_SZ];
    size_t  data_rx_len;
    bool    data_connected_ev;
    bool    data_eof_ev;
    bool    data_close_pending;

    uint32_t total_transfers;
    char status[44];
} lwip_ftp_t;

static lwip_ftp_t s_ftp;
/* Static drain buffers (NEVER place 4 KB+ buffers on RP2350's Core 0 stack!) */
static uint8_t s_ftp_dbuf[FTP_DATA_RX_SZ];
static uint8_t s_ftp_cbuf[FTP_CTRL_RX_SZ];

static void close_pcb_safe(struct tcp_pcb **ppcb) {
    struct tcp_pcb *pcb = *ppcb;
    if (!pcb) return;
    *ppcb = NULL;
    tcp_arg(pcb, NULL);
    if (pcb->state == LISTEN) {
        /* lwIP LISTEN PCBs are smaller tcp_pcb_listen structs and assert if
         * tcp_recv / tcp_sent / tcp_err / tcp_abort are called on them! */
        tcp_accept(pcb, NULL);
        (void)tcp_close(pcb);
    } else {
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        tcp_err(pcb, NULL);
        if (tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
        }
    }
}

/* ---------------- lwIP callbacks (already hold cyw43 lwIP lock) ---------------- */
static void data_err_cb(void *arg, err_t err) {
    (void)arg; (void)err;
    s_ftp.data_pcb = NULL;
    s_ftp.data_eof_ev = true;
}

static err_t data_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    (void)arg;
    if (err != ERR_OK || p == NULL) {
        if (p) pbuf_free(p);
        s_ftp.data_eof_ev = true;
        close_pcb_safe(&s_ftp.data_pcb);
        return ERR_OK;
    }
    if (s_ftp.data_rx_len + p->tot_len > sizeof(s_ftp.data_rx)) {
        /* Back-pressure lwIP until Core 0 drains s_ftp.data_rx to SD */
        return ERR_MEM;
    }
    pbuf_copy_partial(p, s_ftp.data_rx + s_ftp.data_rx_len, p->tot_len, 0);
    s_ftp.data_rx_len += p->tot_len;
    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t data_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    if (s_ftp.data_pcb) {
        close_pcb_safe(&s_ftp.data_pcb);
    }
    s_ftp.data_pcb = newpcb;
    tcp_nagle_disable(newpcb);
    tcp_arg(newpcb, &s_ftp);
    tcp_recv(newpcb, data_recv_cb);
    tcp_err(newpcb, data_err_cb);
    s_ftp.data_connected_ev = true;
    /* Only accept one data connection per PASV */
    close_pcb_safe(&s_ftp.data_listen_pcb);
    return ERR_OK;
}

/* Must be called with cyw43 lwIP lock held */
static void flush_ctrl_tx_locked(void) {
    if (!s_ftp.ctrl_pcb) {
        s_ftp.ctrl_tx_len = 0;
        return;
    }
    if (s_ftp.ctrl_tx_len > 0) {
        size_t avail = (size_t)tcp_sndbuf(s_ftp.ctrl_pcb);
        size_t n = s_ftp.ctrl_tx_len < avail ? s_ftp.ctrl_tx_len : avail;
        if (n > 0) {
            err_t err = tcp_write(s_ftp.ctrl_pcb, s_ftp.ctrl_tx, (u16_t)n, TCP_WRITE_FLAG_COPY);
            if (err == ERR_OK) {
                if (n < s_ftp.ctrl_tx_len) {
                    memmove(s_ftp.ctrl_tx, s_ftp.ctrl_tx + n, s_ftp.ctrl_tx_len - n);
                }
                s_ftp.ctrl_tx_len -= n;
                tcp_output(s_ftp.ctrl_pcb);
            }
        }
    }
    if (s_ftp.ctrl_close_pending && s_ftp.ctrl_tx_len == 0) {
        s_ftp.ctrl_close_pending = false;
        close_pcb_safe(&s_ftp.ctrl_pcb);
        s_ftp.ctrl_closed_ev = true;
    }
}

/* Must be called with cyw43 lwIP lock held */
static void try_close_data_locked(void) {
    if (!s_ftp.data_close_pending) return;
    if (!s_ftp.data_pcb) {
        s_ftp.data_close_pending = false;
        return;
    }
    struct tcp_pcb *pcb = s_ftp.data_pcb;
    tcp_output(pcb);
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    if (tcp_close(pcb) == ERR_OK) {
        s_ftp.data_pcb = NULL;
        s_ftp.data_close_pending = false;
    } else {
        /* Re-attach err callback and retry graceful close on next poll tick */
        tcp_arg(pcb, &s_ftp);
        tcp_err(pcb, data_err_cb);
    }
}

static err_t ctrl_sent_cb(void *arg, struct tcp_pcb *tpcb, u16_t len) {
    (void)arg; (void)tpcb; (void)len;
    flush_ctrl_tx_locked();
    return ERR_OK;
}

static void ctrl_err_cb(void *arg, err_t err) {
    (void)arg; (void)err;
    s_ftp.ctrl_pcb = NULL;
    s_ftp.ctrl_tx_len = 0;
    s_ftp.ctrl_close_pending = false;
    s_ftp.ctrl_closed_ev = true;
}

static err_t ctrl_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    (void)arg;
    if (err != ERR_OK || p == NULL) {
        if (p) pbuf_free(p);
        s_ftp.ctrl_closed_ev = true;
        close_pcb_safe(&s_ftp.ctrl_pcb);
        return ERR_OK;
    }
    if (s_ftp.ctrl_rx_len + p->tot_len > sizeof(s_ftp.ctrl_rx)) {
        return ERR_MEM;
    }
    pbuf_copy_partial(p, s_ftp.ctrl_rx + s_ftp.ctrl_rx_len, p->tot_len, 0);
    s_ftp.ctrl_rx_len += p->tot_len;
    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

/* ---------------- Transport vtable (called from Core 0 vos_ftp_poll) ---------------- */
static void tr_ctrl_send(void *ctx, const char *data, size_t len) {
    (void)ctx;
    if (!data || len == 0) return;
    cyw43_arch_lwip_begin();
    if (s_ftp.ctrl_pcb) {
        size_t space = sizeof(s_ftp.ctrl_tx) - s_ftp.ctrl_tx_len;
        size_t copy = len < space ? len : space;
        if (copy > 0) {
            memcpy(s_ftp.ctrl_tx + s_ftp.ctrl_tx_len, data, copy);
            s_ftp.ctrl_tx_len += copy;
        }
        flush_ctrl_tx_locked();
    }
    cyw43_arch_lwip_end();
}

static void tr_ctrl_close(void *ctx) {
    (void)ctx;
    cyw43_arch_lwip_begin();
    s_ftp.ctrl_close_pending = true;
    flush_ctrl_tx_locked();
    cyw43_arch_lwip_end();
}

static bool tr_data_listen(void *ctx, uint8_t out_ip[4], uint16_t *out_port) {
    (void)ctx;
    bool ok = false;
    cyw43_arch_lwip_begin();
    s_ftp.data_close_pending = false;
    close_pcb_safe(&s_ftp.data_pcb);
    close_pcb_safe(&s_ftp.data_listen_pcb);
    s_ftp.data_rx_len = 0;
    s_ftp.data_connected_ev = false;
    s_ftp.data_eof_ev = false;

    if (netif_default) {
        const ip4_addr_t *ip4 = netif_ip4_addr(netif_default);
        out_ip[0] = (uint8_t)ip4_addr1_16(ip4);
        out_ip[1] = (uint8_t)ip4_addr2_16(ip4);
        out_ip[2] = (uint8_t)ip4_addr3_16(ip4);
        out_ip[3] = (uint8_t)ip4_addr4_16(ip4);

        for (int tries = 0; tries < 16; tries++) {
            uint16_t port = s_ftp.pasv_port_next++;
            if (s_ftp.pasv_port_next > FTP_PASV_PORT_BASE + 32u) {
                s_ftp.pasv_port_next = FTP_PASV_PORT_BASE;
            }
            struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
            if (!pcb) break;
            if (tcp_bind(pcb, IP_ADDR_ANY, port) == ERR_OK) {
                struct tcp_pcb *lpcb = tcp_listen_with_backlog(pcb, 1);
                if (lpcb) {
                    s_ftp.data_listen_pcb = lpcb;
                    tcp_arg(lpcb, &s_ftp);
                    tcp_accept(lpcb, data_accept_cb);
                    *out_port = port;
                    ok = true;
                    break;
                }
            }
            tcp_close(pcb);
        }
    }
    cyw43_arch_lwip_end();
    return ok;
}

static bool tr_data_is_connected(void *ctx) {
    (void)ctx;
    cyw43_arch_lwip_begin();
    bool c = (s_ftp.data_pcb != NULL && !s_ftp.data_close_pending);
    cyw43_arch_lwip_end();
    return c;
}

static size_t tr_data_send_avail(void *ctx) {
    (void)ctx;
    cyw43_arch_lwip_begin();
    size_t avail = (s_ftp.data_pcb && !s_ftp.data_close_pending) ? (size_t)tcp_sndbuf(s_ftp.data_pcb) : 0u;
    cyw43_arch_lwip_end();
    return avail;
}

static bool tr_data_send(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    bool ok = false;
    err_t werr = ERR_OK;
    cyw43_arch_lwip_begin();
    if (s_ftp.data_pcb && !s_ftp.data_close_pending && len > 0 && tcp_sndbuf(s_ftp.data_pcb) >= len) {
        werr = tcp_write(s_ftp.data_pcb, data, (u16_t)len, TCP_WRITE_FLAG_COPY);
        if (werr == ERR_OK) {
            tcp_output(s_ftp.data_pcb);
            ok = true;
        }
    }
    cyw43_arch_lwip_end();
    if (!ok && werr != ERR_OK) {
        vos_log("FTP", "data_send err=%d len=%u", (int)werr, (unsigned)len);
    }
    return ok;
}

static void tr_data_close(void *ctx) {
    (void)ctx;
    cyw43_arch_lwip_begin();
    close_pcb_safe(&s_ftp.data_listen_pcb);
    if (s_ftp.data_pcb) {
        s_ftp.data_close_pending = true;
        try_close_data_locked();
    }
    cyw43_arch_lwip_end();
}

static void attach_ctrl_pcb_locked(struct tcp_pcb *pcb) {
    s_ftp.ctrl_pcb = pcb;
    s_ftp.ctrl_rx_len = 0;
    s_ftp.ctrl_tx_len = 0;
    s_ftp.ctrl_close_pending = false;
    s_ftp.ctrl_closed_ev = false;
    s_ftp.data_rx_len = 0;
    s_ftp.data_connected_ev = false;
    s_ftp.data_eof_ev = false;
    s_ftp.data_close_pending = false;
    tcp_nagle_disable(pcb);
    tcp_arg(pcb, &s_ftp);
    tcp_recv(pcb, ctrl_recv_cb);
    tcp_sent(pcb, ctrl_sent_cb);
    tcp_err(pcb, ctrl_err_cb);
}

static err_t ctrl_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    if (s_ftp.ctrl_pcb != NULL) {
        if (s_ftp.data_pcb != NULL) {
            /* Busy transferring data on existing connection */
            tcp_abort(newpcb);
            return ERR_ABRT;
        }
        /* Replace idle / half-open control connection cleanly (WinSCP reconnect) */
        close_pcb_safe(&s_ftp.ctrl_pcb);
        close_pcb_safe(&s_ftp.pending_ctrl_pcb);
        s_ftp.ctrl_closed_ev = true;
        s_ftp.pending_ctrl_pcb = newpcb;
        tcp_arg(newpcb, NULL);
        return ERR_OK;
    }
    attach_ctrl_pcb_locked(newpcb);
    return ERR_OK;
}

static void update_status_str(void) {
    if (!s_ftp.running) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP: Off");
        return;
    }
    char ip[20] = "";
    if (!vos_net_get_ip(ip, sizeof(ip))) {
        snprintf(ip, sizeof(ip), "no-ip");
    }
    if (s_ftp.session) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP %s (client)", ip);
    } else {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP %s:%u", ip, (unsigned)FTP_CTRL_PORT);
    }
}

bool vos_ftp_start(void) {
    if (s_ftp.running) return true;
    if (vos_net_wifi_state() != VOS_WIFI_CONNECTED) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP: Need Wi-Fi");
        return false;
    }

    s_ftp.pasv_port_next = FTP_PASV_PORT_BASE;
    bool ok = false;
    cyw43_arch_lwip_begin();
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (pcb) {
        if (tcp_bind(pcb, IP_ADDR_ANY, FTP_CTRL_PORT) == ERR_OK) {
            struct tcp_pcb *lpcb = tcp_listen_with_backlog(pcb, 1);
            if (lpcb) {
                s_ftp.listen_pcb = lpcb;
                tcp_arg(lpcb, &s_ftp);
                tcp_accept(lpcb, ctrl_accept_cb);
                ok = true;
            }
        }
        if (!ok) tcp_close(pcb);
    }
    cyw43_arch_lwip_end();

    if (!ok) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP: Bind err");
        return false;
    }

    s_ftp.running = true;
    /* Give CYW43439 radio full priority to Wi-Fi FTP (pause BLE search + disable PM sleep) */
    vos_bt_mouse_set_wifi_priority(true);
    (void)cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
    update_status_str();
    vos_log("FTP", "Listening on port %u (Wi-Fi PM off, BT search paused)", (unsigned)FTP_CTRL_PORT);
    return true;
}

void vos_ftp_stop(void) {
    if (!s_ftp.running) return;
    if (s_ftp.session) {
        s_ftp.total_transfers += vos_ftp_session_transfers(s_ftp.session);
        vos_ftp_session_destroy(s_ftp.session);
        s_ftp.session = NULL;
    }
    cyw43_arch_lwip_begin();
    close_pcb_safe(&s_ftp.data_pcb);
    close_pcb_safe(&s_ftp.data_listen_pcb);
    close_pcb_safe(&s_ftp.pending_ctrl_pcb);
    close_pcb_safe(&s_ftp.ctrl_pcb);
    close_pcb_safe(&s_ftp.listen_pcb);
    cyw43_arch_lwip_end();

    (void)cyw43_wifi_pm(&cyw43_state, CYW43_DEFAULT_PM);
    vos_bt_mouse_set_wifi_priority(false);
    s_ftp.running = false;
    update_status_str();
}

void vos_ftp_poll(void) {
    if (!s_ftp.running) return;

    /* Create protocol session on Core 0 when a new client arrives */
    cyw43_arch_lwip_begin();
    bool has_ctrl = (s_ftp.ctrl_pcb != NULL);
    bool closed_ev = s_ftp.ctrl_closed_ev;
    cyw43_arch_lwip_end();

    if (has_ctrl && !s_ftp.session && !closed_ev) {
        vos_ftp_transport_t tr = {
            .ctx               = &s_ftp,
            .ctrl_send         = tr_ctrl_send,
            .ctrl_close        = tr_ctrl_close,
            .data_listen       = tr_data_listen,
            .data_is_connected = tr_data_is_connected,
            .data_send_avail   = tr_data_send_avail,
            .data_send         = tr_data_send,
            .data_close        = tr_data_close,
        };
        vos_log("FTP", "Client connected");
        s_ftp.session = vos_ftp_session_create(&tr);
        update_status_str();
    }

    /* Retry any pending control TX or graceful data close even between commands */
    cyw43_arch_lwip_begin();
    flush_ctrl_tx_locked();
    try_close_data_locked();
    cyw43_arch_lwip_end();

    if (!s_ftp.session) return;

    /* Drain incoming data channel bytes (STOR upload) */
    size_t dlen = 0;
    bool dconn = false;
    bool deof = false;

    cyw43_arch_lwip_begin();
    dconn = s_ftp.data_connected_ev;
    s_ftp.data_connected_ev = false;
    if (s_ftp.data_rx_len > 0) {
        dlen = s_ftp.data_rx_len;
        memcpy(s_ftp_dbuf, s_ftp.data_rx, dlen);
        s_ftp.data_rx_len = 0;
    }
    deof = s_ftp.data_eof_ev;
    s_ftp.data_eof_ev = false;
    cyw43_arch_lwip_end();

    if (dconn) {
        vos_log("FTP", "PASV data connected");
        vos_ftp_session_on_data_connected(s_ftp.session);
    }
    if (dlen > 0) vos_ftp_session_on_data_rx(s_ftp.session, s_ftp_dbuf, dlen);
    if (deof) {
        vos_log("FTP", "PASV data EOF");
        vos_ftp_session_on_data_eof(s_ftp.session);
    }

    /* Drain incoming control commands */
    size_t clen = 0;
    cyw43_arch_lwip_begin();
    if (s_ftp.ctrl_rx_len > 0) {
        clen = s_ftp.ctrl_rx_len;
        memcpy(s_ftp_cbuf, s_ftp.ctrl_rx, clen);
        s_ftp.ctrl_rx_len = 0;
    }
    closed_ev = s_ftp.ctrl_closed_ev;
    cyw43_arch_lwip_end();

    if (clen > 0) {
        vos_ftp_session_on_ctrl_rx(s_ftp.session, s_ftp_cbuf, clen);
    }

    /* Pump outgoing LIST / RETR chunks */
    vos_ftp_session_poll(s_ftp.session);

    if (closed_ev) {
        vos_log("FTP", "Client disconnected");
        s_ftp.total_transfers += vos_ftp_session_transfers(s_ftp.session);
        vos_ftp_session_destroy(s_ftp.session);
        s_ftp.session = NULL;
        cyw43_arch_lwip_begin();
        s_ftp.ctrl_tx_len = 0;
        s_ftp.ctrl_close_pending = false;
        s_ftp.data_close_pending = false;
        close_pcb_safe(&s_ftp.data_pcb);
        close_pcb_safe(&s_ftp.data_listen_pcb);
        close_pcb_safe(&s_ftp.ctrl_pcb);
        s_ftp.ctrl_closed_ev = false;
        if (s_ftp.pending_ctrl_pcb) {
            struct tcp_pcb *next = s_ftp.pending_ctrl_pcb;
            s_ftp.pending_ctrl_pcb = NULL;
            attach_ctrl_pcb_locked(next);
        }
        cyw43_arch_lwip_end();
        update_status_str();
    }
}

bool vos_ftp_is_running(void) {
    return s_ftp.running;
}

bool vos_ftp_is_busy(void) {
    return s_ftp.running && vos_ftp_session_is_busy(s_ftp.session);
}

uint16_t vos_ftp_port(void) {
    return FTP_CTRL_PORT;
}

const char *vos_ftp_status_text(void) {
    if (!s_ftp.status[0]) update_status_str();
    return s_ftp.status;
}

uint32_t vos_ftp_transfer_count(void) {
    uint32_t cur = s_ftp.session ? vos_ftp_session_transfers(s_ftp.session) : 0u;
    return s_ftp.total_transfers + cur;
}
