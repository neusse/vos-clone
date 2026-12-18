#ifndef VOS_FTP_H
#define VOS_FTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Built-in non-blocking Passive-Mode FTP server for V OS.
 * Runs in the background while V OS stays interactive:
 *   PicoCalc : ftp://picocalc:picocalc@<pico-ip>:21/
 *   Simulator: ftp://picocalc:picocalc@127.0.0.1:2121/ */

#define VOS_FTP_DEFAULT_USER "picocalc"
#define VOS_FTP_DEFAULT_PASS "picocalc"

bool        vos_ftp_start(void);
void        vos_ftp_stop(void);
void        vos_ftp_poll(void);
bool        vos_ftp_is_running(void);
bool        vos_ftp_is_busy(void);
uint16_t    vos_ftp_port(void);
const char *vos_ftp_status_text(void);
uint32_t    vos_ftp_transfer_count(void);

/* --------------------------------------------------------------------------
 * Portable core protocol session API (used by lwIP & POSIX transports + tests)
 * -------------------------------------------------------------------------- */
typedef enum {
    VOS_FTP_DATA_NONE = 0,
    VOS_FTP_DATA_LIST,
    VOS_FTP_DATA_NLST,
    VOS_FTP_DATA_RETR,
    VOS_FTP_DATA_STOR
} vos_ftp_data_op_t;

typedef struct vos_ftp_transport {
    void *ctx;
    void (*ctrl_send)(void *ctx, const char *data, size_t len);
    void (*ctrl_close)(void *ctx);
    bool (*data_listen)(void *ctx, uint8_t out_ip[4], uint16_t *out_port);
    bool (*data_is_connected)(void *ctx);
    size_t (*data_send_avail)(void *ctx);
    bool (*data_send)(void *ctx, const uint8_t *data, size_t len);
    void (*data_close)(void *ctx);
} vos_ftp_transport_t;

typedef struct vos_ftp_session vos_ftp_session_t;

vos_ftp_session_t *vos_ftp_session_create(const vos_ftp_transport_t *tr);
void               vos_ftp_session_destroy(vos_ftp_session_t *s);
void               vos_ftp_session_on_ctrl_rx(vos_ftp_session_t *s, const uint8_t *data, size_t len);
void               vos_ftp_session_on_data_connected(vos_ftp_session_t *s);
void               vos_ftp_session_on_data_rx(vos_ftp_session_t *s, const uint8_t *data, size_t len);
void               vos_ftp_session_on_data_eof(vos_ftp_session_t *s);
void               vos_ftp_session_poll(vos_ftp_session_t *s);
bool               vos_ftp_session_is_busy(const vos_ftp_session_t *s);
uint32_t           vos_ftp_session_transfers(const vos_ftp_session_t *s);

#endif /* VOS_FTP_H */
