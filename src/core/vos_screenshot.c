#include "core/vos_screenshot.h"
#include "core/vos_net.h"

#include <stdio.h>
#include <string.h>

static void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void pick_screenshot_path(char *path, size_t path_sz) {
    vos_fs_stat_t st;

#ifndef VOS_TESTS
    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        snprintf(path, path_sz, "/Images/shot_%04d%02d%02d_%02d%02d%02d.bmp",
                 dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec);
        if (vos_fs_stat(path, &st) != VOS_FS_OK) {
            return;
        }
        for (int s = 1; s < 100; s++) {
            snprintf(path, path_sz, "/Images/shot_%04d%02d%02d_%02d%02d%02d_%02d.bmp",
                     dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec, s);
            if (vos_fs_stat(path, &st) != VOS_FS_OK) {
                return;
            }
        }
    }
#endif

    for (int i = 1; i <= 9999; i++) {
        snprintf(path, path_sz, "/Images/shot_%04d.bmp", i);
        if (vos_fs_stat(path, &st) != VOS_FS_OK) {
            return;
        }
    }
    snprintf(path, path_sz, "/Images/shot_last.bmp");
}

vos_fs_err_t vos_screenshot_save(const uint16_t *fb, int width, int height,
                                 char *out_path, size_t out_path_size) {
    if (!fb || width <= 0 || height <= 0 || width > 640) {
        return VOS_FS_ERR_INVALID_PATH;
    }
    if (!vos_fs_is_mounted()) {
        return VOS_FS_ERR_NO_MEDIA;
    }

    (void)vos_fs_mkdir("/Images");

    char path[VOS_FS_MAX_PATH];
    pick_screenshot_path(path, sizeof(path));

    uint32_t row_bytes = (uint32_t)width * 3u;
    uint32_t row_stride = (row_bytes + 3u) & ~3u; /* 4-byte BMP row alignment */
    uint32_t pixel_bytes = row_stride * (uint32_t)height;
    uint32_t file_size = 54u + pixel_bytes;

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    /* BITMAPFILEHEADER (14 bytes) */
    hdr[0] = 'B';
    hdr[1] = 'M';
    put_le32(hdr + 2, file_size);
    put_le32(hdr + 10, 54u);
    /* BITMAPINFOHEADER (40 bytes) */
    put_le32(hdr + 14, 40u);
    put_le32(hdr + 18, (uint32_t)width);
    put_le32(hdr + 22, (uint32_t)height); /* Positive = classic bottom-up BMP */
    put_le16(hdr + 26, 1u);               /* Planes */
    put_le16(hdr + 28, 24u);              /* 24-bit BGR */
    put_le32(hdr + 34, pixel_bytes);

    vos_file_t *f = NULL;
    vos_fs_err_t err = vos_fs_open(path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f);
    if (err != VOS_FS_OK) {
        return err;
    }

    size_t written = 0;
    err = vos_fs_write(f, hdr, sizeof(hdr), &written);
    if (err != VOS_FS_OK) {
        vos_fs_close(f);
        return err;
    }

    /* Convert and write bottom-up scanlines (static buffer to keep Core 0 stack small) */
    static uint8_t s_row_buf[640 * 3 + 4];
    memset(s_row_buf + row_bytes, 0, row_stride - row_bytes);

    for (int y = height - 1; y >= 0; y--) {
        const uint16_t *src = fb + (size_t)y * (size_t)width;
        uint8_t *dst = s_row_buf;
        for (int x = 0; x < width; x++) {
            uint16_t px = src[x];
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1Fu);
            uint8_t g6 = (uint8_t)((px >> 5)  & 0x3Fu);
            uint8_t b5 = (uint8_t)(px & 0x1Fu);
            dst[0] = (uint8_t)((b5 << 3) | (b5 >> 2)); /* B */
            dst[1] = (uint8_t)((g6 << 2) | (g6 >> 4)); /* G */
            dst[2] = (uint8_t)((r5 << 3) | (r5 >> 2)); /* R */
            dst += 3;
        }
        err = vos_fs_write(f, s_row_buf, row_stride, &written);
        if (err != VOS_FS_OK) {
            vos_fs_close(f);
            return err;
        }
    }

    err = vos_fs_close(f);
    if (err == VOS_FS_OK && out_path && out_path_size > 0) {
        snprintf(out_path, out_path_size, "%s", path);
    }
    return err;
}
