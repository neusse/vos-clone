#define _POSIX_C_SOURCE 200809L
#include "core/vos_fs.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

struct vos_file {
    FILE *fp;
};

struct vos_dir {
    DIR *dp;
    char dir_vpath[VOS_FS_MAX_PATH];
};

static char s_sim_root[256] = "./sim-sd";
static bool s_mounted = false;

static vos_fs_err_t map_errno(int e) {
    switch (e) {
        case ENOENT:  return VOS_FS_ERR_NOT_FOUND;
        case EEXIST:  return VOS_FS_ERR_EXISTS;
        case EISDIR:  return VOS_FS_ERR_IS_DIR;
        case ENOTDIR: return VOS_FS_ERR_NOT_DIR;
        case ENOSPC:  return VOS_FS_ERR_NO_SPACE;
        default:      return VOS_FS_ERR_IO;
    }
}

static vos_fs_err_t resolve_host_path(const char *vpath, char *out_host, size_t out_size) {
    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(vpath, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;

    int written;
    if (strcmp(norm, "/") == 0) {
        written = snprintf(out_host, out_size, "%s", s_sim_root);
    } else {
        written = snprintf(out_host, out_size, "%s%s", s_sim_root, norm);
    }
    if (written < 0 || (size_t)written >= out_size) {
        return VOS_FS_ERR_INVALID_PATH;
    }
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_init(const char *sim_root) {
    if (sim_root && sim_root[0] != '\0') {
        snprintf(s_sim_root, sizeof(s_sim_root), "%s", sim_root);
    } else {
        snprintf(s_sim_root, sizeof(s_sim_root), "./sim-sd");
    }
    s_mounted = false;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_mount(void) {
    if (mkdir(s_sim_root, 0755) != 0 && errno != EEXIST) {
        return map_errno(errno);
    }
    s_mounted = true;
    return VOS_FS_OK;
}

void vos_fs_unmount(void) {
    s_mounted = false;
}

bool vos_fs_is_mounted(void) {
    return s_mounted;
}

void vos_fs_poll(void) {
    /* Simulator storage is always available once mounted */
}

vos_fs_err_t vos_fs_open(const char *path, uint32_t flags, vos_file_t **out_file) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_file) return VOS_FS_ERR_INVALID_PATH;

    char host[512];
    vos_fs_err_t err = resolve_host_path(path, host, sizeof(host));
    if (err != VOS_FS_OK) return err;

    const char *mode = "rb";
    bool want_r = (flags & VOS_FS_READ) != 0;
    bool want_w = (flags & VOS_FS_WRITE) != 0;
    bool want_c = (flags & VOS_FS_CREATE) != 0;
    bool want_t = (flags & VOS_FS_TRUNC) != 0;
    bool want_a = (flags & VOS_FS_APPEND) != 0;

    if (want_a) {
        mode = want_r ? "a+b" : "ab";
    } else if (want_w && want_t) {
        mode = want_r ? "w+b" : "wb";
    } else if (want_w) {
        /* Open existing or create if requested */
        FILE *probe = fopen(host, "r+b");
        if (probe) {
            vos_file_t *f = (vos_file_t *)malloc(sizeof(*f));
            if (!f) { fclose(probe); return VOS_FS_ERR_IO; }
            f->fp = probe;
            *out_file = f;
            return VOS_FS_OK;
        }
        if (!want_c) {
            return map_errno(errno);
        }
        mode = want_r ? "w+b" : "wb";
    }

    FILE *fp = fopen(host, mode);
    if (!fp) {
        return map_errno(errno);
    }
    vos_file_t *f = (vos_file_t *)malloc(sizeof(*f));
    if (!f) {
        fclose(fp);
        return VOS_FS_ERR_IO;
    }
    f->fp = fp;
    *out_file = f;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_read(vos_file_t *file, void *buf, size_t len, size_t *out_read) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->fp) return VOS_FS_ERR_IO;
    size_t n = fread(buf, 1, len, file->fp);
    if (out_read) *out_read = n;
    if (ferror(file->fp)) return VOS_FS_ERR_IO;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_write(vos_file_t *file, const void *buf, size_t len, size_t *out_written) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->fp) return VOS_FS_ERR_IO;
    size_t n = fwrite(buf, 1, len, file->fp);
    if (out_written) *out_written = n;
    if (n < len || ferror(file->fp)) return VOS_FS_ERR_IO;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_seek(vos_file_t *file, uint32_t offset) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->fp) return VOS_FS_ERR_IO;
    if (fseek(file->fp, (long)offset, SEEK_SET) != 0) {
        return VOS_FS_ERR_IO;
    }
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_close(vos_file_t *file) {
    if (!file) return VOS_FS_OK;
    int rc = 0;
    if (file->fp) {
        rc = fclose(file->fp);
    }
    free(file);
    return (rc == 0) ? VOS_FS_OK : VOS_FS_ERR_IO;
}

vos_fs_err_t vos_fs_opendir(const char *path, vos_dir_t **out_dir) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_dir) return VOS_FS_ERR_INVALID_PATH;

    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;

    char host[512];
    err = resolve_host_path(norm, host, sizeof(host));
    if (err != VOS_FS_OK) return err;

    DIR *dp = opendir(host);
    if (!dp) return map_errno(errno);

    vos_dir_t *d = (vos_dir_t *)malloc(sizeof(*d));
    if (!d) {
        closedir(dp);
        return VOS_FS_ERR_IO;
    }
    d->dp = dp;
    snprintf(d->dir_vpath, sizeof(d->dir_vpath), "%s", norm);
    *out_dir = d;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_readdir(vos_dir_t *dir, vos_fs_dirent_t *out_entry, bool *out_has_entry) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!dir || !dir->dp || !out_entry || !out_has_entry) return VOS_FS_ERR_IO;

    struct dirent *de;
    while ((de = readdir(dir->dp)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        snprintf(out_entry->name, sizeof(out_entry->name), "%s", de->d_name);

        char child_vpath[600];
        if (strcmp(dir->dir_vpath, "/") == 0) {
            snprintf(child_vpath, sizeof(child_vpath), "/%s", de->d_name);
        } else {
            snprintf(child_vpath, sizeof(child_vpath), "%s/%s", dir->dir_vpath, de->d_name);
        }
        vos_fs_stat_t st;
        if (vos_fs_stat(child_vpath, &st) == VOS_FS_OK) {
            out_entry->size = st.size;
            out_entry->is_dir = st.is_dir;
        } else {
            out_entry->size = 0;
            out_entry->is_dir = false;
        }
        *out_has_entry = true;
        return VOS_FS_OK;
    }

    *out_has_entry = false;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_closedir(vos_dir_t *dir) {
    if (!dir) return VOS_FS_OK;
    if (dir->dp) closedir(dir->dp);
    free(dir);
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_stat(const char *path, vos_fs_stat_t *out_stat) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_stat) return VOS_FS_ERR_INVALID_PATH;

    char host[512];
    vos_fs_err_t err = resolve_host_path(path, host, sizeof(host));
    if (err != VOS_FS_OK) return err;

    struct stat st;
    if (stat(host, &st) != 0) return map_errno(errno);

    out_stat->is_dir = S_ISDIR(st.st_mode);
    out_stat->size = out_stat->is_dir ? 0u : (uint32_t)st.st_size;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_mkdir(const char *path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;

    char host[512];
    vos_fs_err_t err = resolve_host_path(path, host, sizeof(host));
    if (err != VOS_FS_OK) return err;

    if (mkdir(host, 0755) != 0) return map_errno(errno);
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_remove(const char *path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;

    char host[512];
    vos_fs_err_t err = resolve_host_path(path, host, sizeof(host));
    if (err != VOS_FS_OK) return err;

    if (remove(host) != 0) return map_errno(errno);
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_rename(const char *old_path, const char *new_path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;

    char host_old[512], host_new[512];
    vos_fs_err_t err = resolve_host_path(old_path, host_old, sizeof(host_old));
    if (err != VOS_FS_OK) return err;
    err = resolve_host_path(new_path, host_new, sizeof(host_new));
    if (err != VOS_FS_OK) return err;

    if (rename(host_old, host_new) != 0) return map_errno(errno);
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_space_info(vos_fs_space_t *out_space) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_space) return VOS_FS_ERR_INVALID_PATH;

    struct statvfs vfs;
    if (statvfs(s_sim_root, &vfs) != 0) return map_errno(errno);
    out_space->total_bytes = (uint64_t)vfs.f_blocks * (uint64_t)vfs.f_frsize;
    out_space->free_bytes  = (uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize;
    return VOS_FS_OK;
}
