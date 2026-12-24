#ifndef VOS_CC_IO_H
#define VOS_CC_IO_H

/* Thin adapter bridging pshell's cc.c file/console macros onto V OS (vos_fs + vos_cc_printf). */

#include "cc/vos_cc.h"
#include "core/vos_fs.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LFS_ERR_OK   0
#define LFS_O_RDONLY 1
#define LFS_O_WRONLY 2
#define LFS_O_RDWR   3
#define LFS_O_CREAT  0x0100
#define LFS_O_EXCL   0x0200
#define LFS_O_TRUNC  0x0400
#define LFS_O_APPEND 0x0800

#define LFS_SEEK_SET 0
#define LFS_SEEK_CUR 1
#define LFS_SEEK_END 2

typedef struct {
    vos_file_t *fp;
    uint32_t    pos;
    uint32_t    size;
} lfs_file_t;

typedef struct {
    vos_dir_t *dp;
} lfs_dir_t;

static inline int fs_file_open(lfs_file_t *f, const char *path, int lfs_mode) {
    if (!f || !path) return -1;
    uint32_t flags = 0;
    int acc = lfs_mode & 3;
    if (acc == LFS_O_RDONLY || acc == LFS_O_RDWR) flags |= VOS_FS_READ;
    if (acc == LFS_O_WRONLY || acc == LFS_O_RDWR) flags |= VOS_FS_WRITE;
    if (lfs_mode & LFS_O_CREAT)  flags |= VOS_FS_CREATE;
    if (lfs_mode & LFS_O_TRUNC)  flags |= VOS_FS_TRUNC;
    if (lfs_mode & LFS_O_APPEND) flags |= VOS_FS_APPEND;
    if (flags == 0) flags = VOS_FS_READ;

    f->fp = NULL;
    f->pos = 0;
    f->size = 0;
    if (vos_fs_open(path, flags, &f->fp) != VOS_FS_OK) return -1;
    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) == VOS_FS_OK && !st.is_dir) {
        f->size = st.size;
    }
    return LFS_ERR_OK;
}

static inline int fs_file_close(lfs_file_t *f) {
    if (!f || !f->fp) return 0;
    vos_fs_err_t e = vos_fs_close(f->fp);
    f->fp = NULL;
    return (e == VOS_FS_OK) ? 0 : -1;
}

static inline int fs_file_read(lfs_file_t *f, void *buf, int len) {
    if (!f || !f->fp || !buf || len < 0) return -1;
    size_t got = 0;
    if (vos_fs_read(f->fp, buf, (size_t)len, &got) != VOS_FS_OK) return -1;
    f->pos += (uint32_t)got;
    return (int)got;
}

static inline int fs_file_write(lfs_file_t *f, const void *buf, int len) {
    if (!f || !f->fp || !buf || len < 0) return -1;
    size_t put = 0;
    if (vos_fs_write(f->fp, buf, (size_t)len, &put) != VOS_FS_OK) return -1;
    f->pos += (uint32_t)put;
    if (f->pos > f->size) f->size = f->pos;
    return (int)put;
}

static inline int fs_file_seek(lfs_file_t *f, int off, int whence) {
    if (!f || !f->fp) return -1;
    int target = 0;
    if (whence == LFS_SEEK_SET) target = off;
    else if (whence == LFS_SEEK_CUR) target = (int)f->pos + off;
    else if (whence == LFS_SEEK_END) target = (int)f->size + off;
    if (target < 0) target = 0;
    if (vos_fs_seek(f->fp, (uint32_t)target) != VOS_FS_OK) return -1;
    f->pos = (uint32_t)target;
    return (int)f->pos;
}

static inline int fs_dir_open(lfs_dir_t *d, const char *path) {
    if (!d || !path) return -1;
    d->dp = NULL;
    return (vos_fs_opendir(path, &d->dp) == VOS_FS_OK) ? LFS_ERR_OK : -1;
}

static inline int fs_dir_read(lfs_dir_t *d, void *buf) {
    if (!d || !d->dp || !buf) return -1;
    vos_fs_dirent_t ent;
    bool has = false;
    if (vos_fs_readdir(d->dp, &ent, &has) != VOS_FS_OK) return -1;
    if (!has) return 0;
    memcpy(buf, ent.name, strlen(ent.name) + 1);
    return 1;
}

static inline int fs_dir_close(lfs_dir_t *d) {
    if (!d || !d->dp) return 0;
    vos_fs_err_t e = vos_fs_closedir(d->dp);
    d->dp = NULL;
    return (e == VOS_FS_OK) ? 0 : -1;
}

static inline int fs_remove(const char *path) {
    return (vos_fs_remove(path) == VOS_FS_OK) ? 0 : -1;
}

static inline int fs_rename(const char *oldp, const char *newp) {
    return (vos_fs_rename(oldp, newp) == VOS_FS_OK) ? 0 : -1;
}

static inline int fs_setattr(const char *path, int type, const void *buf, int len) {
    (void)path; (void)type; (void)buf; (void)len;
    return -1;
}

static inline int fs_getattr(const char *path, int type, void *buf, int len) {
    (void)path; (void)type; (void)buf; (void)len;
    return -1;
}

#endif /* VOS_CC_IO_H */
