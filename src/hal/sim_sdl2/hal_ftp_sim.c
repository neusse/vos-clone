#include "core/vos_ftp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define SIM_FTP_PORT 2121u

typedef struct {
    bool running;
    int listen_fd;
    int ctrl_fd;
    int data_listen_fd;
    int data_fd;

    vos_ftp_session_t *session;
    uint32_t total_transfers;
    char status[44];
} sim_ftp_t;

static sim_ftp_t s_ftp = {
    .listen_fd      = -1,
    .ctrl_fd        = -1,
    .data_listen_fd = -1,
    .data_fd        = -1,
};

static void set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void close_fd(int *pfd) {
    if (*pfd >= 0) {
        close(*pfd);
        *pfd = -1;
    }
}

static void tr_ctrl_send(void *ctx, const char *data, size_t len) {
    (void)ctx;
    if (s_ftp.ctrl_fd >= 0 && len > 0) {
        (void)send(s_ftp.ctrl_fd, data, len, MSG_NOSIGNAL);
    }
}

static void tr_ctrl_close(void *ctx) {
    (void)ctx;
    close_fd(&s_ftp.ctrl_fd);
}

static bool tr_data_listen(void *ctx, uint8_t out_ip[4], uint16_t *out_port) {
    (void)ctx;
    close_fd(&s_ftp.data_fd);
    close_fd(&s_ftp.data_listen_fd);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; /* OS-assigned ephemeral passive port */

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 1) != 0) {
        close(fd);
        return false;
    }

    socklen_t alen = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        close(fd);
        return false;
    }
    set_nonblock(fd);
    s_ftp.data_listen_fd = fd;

    out_ip[0] = 127; out_ip[1] = 0; out_ip[2] = 0; out_ip[3] = 1;
    *out_port = ntohs(addr.sin_port);
    return true;
}

static bool tr_data_is_connected(void *ctx) {
    (void)ctx;
    return s_ftp.data_fd >= 0;
}

static size_t tr_data_send_avail(void *ctx) {
    (void)ctx;
    return s_ftp.data_fd >= 0 ? 4096u : 0u;
}

static bool tr_data_send(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    if (s_ftp.data_fd < 0 || len == 0) return false;
    ssize_t n = send(s_ftp.data_fd, data, len, MSG_NOSIGNAL);
    return n == (ssize_t)len;
}

static void tr_data_close(void *ctx) {
    (void)ctx;
    close_fd(&s_ftp.data_fd);
    close_fd(&s_ftp.data_listen_fd);
}

static void update_status(void) {
    if (!s_ftp.running) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP: Off");
    } else if (s_ftp.session) {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP 127.0.0.1:%u (on)", (unsigned)SIM_FTP_PORT);
    } else {
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP 127.0.0.1:%u", (unsigned)SIM_FTP_PORT);
    }
}

bool vos_ftp_start(void) {
    if (s_ftp.running) return true;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(SIM_FTP_PORT);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 1) != 0) {
        close(fd);
        snprintf(s_ftp.status, sizeof(s_ftp.status), "FTP: Bind err");
        return false;
    }
    set_nonblock(fd);
    s_ftp.listen_fd = fd;
    s_ftp.running = true;
    update_status();
    return true;
}

void vos_ftp_stop(void) {
    if (!s_ftp.running) return;
    if (s_ftp.session) {
        s_ftp.total_transfers += vos_ftp_session_transfers(s_ftp.session);
        vos_ftp_session_destroy(s_ftp.session);
        s_ftp.session = NULL;
    }
    close_fd(&s_ftp.data_fd);
    close_fd(&s_ftp.data_listen_fd);
    close_fd(&s_ftp.ctrl_fd);
    close_fd(&s_ftp.listen_fd);
    s_ftp.running = false;
    update_status();
}

void vos_ftp_poll(void) {
    if (!s_ftp.running) return;

    if (s_ftp.ctrl_fd < 0 && s_ftp.listen_fd >= 0) {
        int cfd = accept(s_ftp.listen_fd, NULL, NULL);
        if (cfd >= 0) {
            set_nonblock(cfd);
            s_ftp.ctrl_fd = cfd;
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
            s_ftp.session = vos_ftp_session_create(&tr);
            update_status();
        }
    }

    if (!s_ftp.session) return;

    /* Accept pending PASV data connection */
    if (s_ftp.data_listen_fd >= 0 && s_ftp.data_fd < 0) {
        int dfd = accept(s_ftp.data_listen_fd, NULL, NULL);
        if (dfd >= 0) {
            set_nonblock(dfd);
            s_ftp.data_fd = dfd;
            close_fd(&s_ftp.data_listen_fd);
            vos_ftp_session_on_data_connected(s_ftp.session);
        }
    }

    /* Read incoming data channel (STOR upload) */
    if (s_ftp.data_fd >= 0) {
        uint8_t buf[2048];
        ssize_t n = recv(s_ftp.data_fd, buf, sizeof(buf), 0);
        if (n > 0) {
            vos_ftp_session_on_data_rx(s_ftp.session, buf, (size_t)n);
        } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            vos_ftp_session_on_data_eof(s_ftp.session);
            close_fd(&s_ftp.data_fd);
        }
    }

    /* Read incoming control commands */
    if (s_ftp.ctrl_fd >= 0) {
        uint8_t buf[256];
        ssize_t n = recv(s_ftp.ctrl_fd, buf, sizeof(buf), 0);
        if (n > 0) {
            vos_ftp_session_on_ctrl_rx(s_ftp.session, buf, (size_t)n);
        } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            close_fd(&s_ftp.ctrl_fd);
        }
    }

    if (s_ftp.session) {
        vos_ftp_session_poll(s_ftp.session);
    }

    if (s_ftp.ctrl_fd < 0 && s_ftp.session) {
        s_ftp.total_transfers += vos_ftp_session_transfers(s_ftp.session);
        vos_ftp_session_destroy(s_ftp.session);
        s_ftp.session = NULL;
        close_fd(&s_ftp.data_fd);
        close_fd(&s_ftp.data_listen_fd);
        update_status();
    }
}

bool vos_ftp_is_running(void) {
    return s_ftp.running;
}

bool vos_ftp_is_busy(void) {
    return s_ftp.running && vos_ftp_session_is_busy(s_ftp.session);
}

uint16_t vos_ftp_port(void) {
    return SIM_FTP_PORT;
}

const char *vos_ftp_status_text(void) {
    if (!s_ftp.status[0]) update_status();
    return s_ftp.status;
}

uint32_t vos_ftp_transfer_count(void) {
    uint32_t cur = s_ftp.session ? vos_ftp_session_transfers(s_ftp.session) : 0u;
    return s_ftp.total_transfers + cur;
}
