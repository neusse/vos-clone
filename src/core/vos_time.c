#include "core/vos_net.h"

#include <string.h>

/* Seconds between 1900-01-01 (NTP epoch) and 1970-01-01 (Unix epoch) */
#define NTP_UNIX_DELTA 2208988800ULL

/* Howard Hinnant's civil-from-days algorithm: exact Gregorian calendar math
 * without pulling in libc localtime_r/mktime tables on RP2350. */
void vos_time_epoch_to_datetime(int64_t epoch_sec, vos_datetime_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    int64_t days = epoch_sec / 86400;
    int64_t rem  = epoch_sec % 86400;
    if (rem < 0) {
        rem += 86400;
        days -= 1;
    }

    out->hour = (int)(rem / 3600);
    out->min  = (int)((rem % 3600) / 60);
    out->sec  = (int)(rem % 60);

    /* 1970-01-01 was Thursday (4) */
    int64_t wd = (days + 4) % 7;
    if (wd < 0) wd += 7;
    out->wday = (int)wd;

    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);                                    /* [0, 146096] */
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;       /* [0, 399] */
    int64_t y = (int64_t)yoe + era * 400;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);                      /* [0, 365] */
    uint32_t mp  = (5u * doy + 2u) / 153u;                                          /* [0, 11] */
    uint32_t d   = doy - (153u * mp + 2u) / 5u + 1u;                                /* [1, 31] */
    uint32_t m   = mp < 10u ? mp + 3u : mp - 9u;                                    /* [1, 12] */
    if (m <= 2u) y += 1;

    out->year  = (int)y;
    out->month = (int)m;
    out->day   = (int)d;
}

uint32_t vos_time_fat_timestamp_from_dt(const vos_datetime_t *dt) {
    if (!dt) return ((2026u - 1980u) << 25) | (1u << 21) | (1u << 16);
    int yr = dt->year;
    if (yr < 1980) yr = 1980;
    if (yr > 2107) yr = 2107;
    uint32_t y = (uint32_t)(yr - 1980);
    uint32_t m = (uint32_t)(dt->month < 1 ? 1 : (dt->month > 12 ? 12 : dt->month));
    uint32_t d = (uint32_t)(dt->day   < 1 ? 1 : (dt->day   > 31 ? 31 : dt->day));
    uint32_t h = (uint32_t)(dt->hour  < 0 ? 0 : (dt->hour  > 23 ? 23 : dt->hour));
    uint32_t n = (uint32_t)(dt->min   < 0 ? 0 : (dt->min   > 59 ? 59 : dt->min));
    uint32_t s = (uint32_t)(dt->sec   < 0 ? 0 : (dt->sec   > 59 ? 59 : dt->sec));
    return (y << 25) | (m << 21) | (d << 16) | (h << 11) | (n << 5) | (s >> 1);
}

bool vos_ntp_parse_packet(const uint8_t *pkt, size_t len, int64_t *out_utc_epoch) {
    if (!pkt || !out_utc_epoch || len < 48u) return false;

    uint8_t mode    = pkt[0] & 0x07u;
    uint8_t stratum = pkt[1];
    /* Accept server reply (mode 4) or broadcast (mode 5), reject KoD (stratum 0) & unsync (16) */
    if ((mode != 4u && mode != 5u) || stratum == 0u || stratum >= 16u) {
        return false;
    }

    uint32_t secs_1900 = ((uint32_t)pkt[40] << 24) |
                         ((uint32_t)pkt[41] << 16) |
                         ((uint32_t)pkt[42] << 8)  |
                         ((uint32_t)pkt[43]);
    if (secs_1900 < (uint32_t)NTP_UNIX_DELTA) {
        return false;
    }

    *out_utc_epoch = (int64_t)((uint64_t)secs_1900 - NTP_UNIX_DELTA);
    return true;
}
