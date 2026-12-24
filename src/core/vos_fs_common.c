#include "core/vos_fs.h"

#include <string.h>

vos_fs_err_t vos_fs_normalize_path(const char *in_path, char *out_path, size_t out_size) {
    if (!in_path || !out_path || out_size < 2 || in_path[0] == '\0') {
        return VOS_FS_ERR_INVALID_PATH;
    }

    const char *segs[64];
    size_t seg_lens[64];
    int depth = 0;

    const char *p = in_path;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (*p == '\0') break;

        const char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t len = (size_t)(p - start);

        if (len == 1 && start[0] == '.') {
            continue;
        }
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (depth == 0) {
                return VOS_FS_ERR_INVALID_PATH; /* Escapes Storage Root */
            }
            depth--;
            continue;
        }
        if (depth >= 64) {
            return VOS_FS_ERR_INVALID_PATH;
        }
        segs[depth] = start;
        seg_lens[depth] = len;
        depth++;
    }

    if (depth == 0) {
        out_path[0] = '/';
        out_path[1] = '\0';
        return VOS_FS_OK;
    }

    size_t pos = 0;
    for (int i = 0; i < depth; i++) {
        if (pos + 1 + seg_lens[i] >= out_size) {
            return VOS_FS_ERR_INVALID_PATH;
        }
        out_path[pos++] = '/';
        memcpy(out_path + pos, segs[i], seg_lens[i]);
        pos += seg_lens[i];
    }
    out_path[pos] = '\0';
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_ensure_layout(void) {
    if (!vos_fs_is_mounted()) {
        return VOS_FS_ERR_NO_MEDIA;
    }

    static const char *ROOT_DIRS[] = {
        "/Apps", "/C", "/Python", "/Python/lib", "/Notes", "/Sheets", "/Draw", "/Images", "/Music", "/System"
    };
    for (size_t i = 0; i < sizeof(ROOT_DIRS) / sizeof(ROOT_DIRS[0]); i++) {
        vos_fs_err_t err = vos_fs_mkdir(ROOT_DIRS[i]);
        if (err != VOS_FS_OK && err != VOS_FS_ERR_EXISTS) {
            return err;
        }
    }
    return VOS_FS_OK;
}
