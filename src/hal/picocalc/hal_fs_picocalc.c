#include "core/vos_fs.h"
#include "core/vos_net.h"
#include "hal/hal.h"
#include "ff.h"

#include <stdio.h>
#include <string.h>

void picocalc_sd_hw_init(void);
bool picocalc_sd_card_inserted(void);
void picocalc_sd_mark_removed(void);

#define MAX_OPEN_FILES 8
#define MAX_OPEN_DIRS  4

struct vos_file {
    bool in_use;
    FIL fil;
};

struct vos_dir {
    bool in_use;
    DIR dir;
};

static FATFS s_fatfs;
static bool s_mounted = false;
static bool s_last_cd = false;
static uint32_t s_last_poll_ms = 0;

static struct vos_file s_files[MAX_OPEN_FILES];
static struct vos_dir  s_dirs[MAX_OPEN_DIRS];

static vos_fs_err_t map_fresult(FRESULT fr) {
    switch (fr) {
        case FR_OK:              return VOS_FS_OK;
        case FR_NO_FILE:
        case FR_NO_PATH:         return VOS_FS_ERR_NOT_FOUND;
        case FR_EXIST:           return VOS_FS_ERR_EXISTS;
        case FR_INVALID_NAME:    return VOS_FS_ERR_INVALID_PATH;
        case FR_NOT_READY:
        case FR_NO_FILESYSTEM:   return VOS_FS_ERR_NO_MEDIA;
        case FR_DENIED:          return VOS_FS_ERR_IO;
        default:                 return VOS_FS_ERR_IO;
    }
}

vos_fs_err_t vos_fs_init(const char *sim_root) {
    (void)sim_root;
    picocalc_sd_hw_init();
    memset(s_files, 0, sizeof(s_files));
    memset(s_dirs, 0, sizeof(s_dirs));
    s_mounted = false;
    s_last_cd = picocalc_sd_card_inserted();
    s_last_poll_ms = hal_millis();
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_mount(void) {
    FRESULT fr = f_mount(&s_fatfs, "", 1);
    if (fr != FR_OK) {
        s_mounted = false;
        return map_fresult(fr);
    }
    s_mounted = true;
    return VOS_FS_OK;
}

void vos_fs_unmount(void) {
    if (s_mounted) {
        for (int i = 0; i < MAX_OPEN_FILES; i++) {
            if (s_files[i].in_use) {
                f_close(&s_files[i].fil);
                s_files[i].in_use = false;
            }
        }
        for (int i = 0; i < MAX_OPEN_DIRS; i++) {
            if (s_dirs[i].in_use) {
                f_closedir(&s_dirs[i].dir);
                s_dirs[i].in_use = false;
            }
        }
        f_mount(NULL, "", 0);
        s_mounted = false;
    }
    picocalc_sd_mark_removed();
}

bool vos_fs_is_mounted(void) {
    return s_mounted;
}

void vos_fs_poll(void) {
    uint32_t now = hal_millis();
    if (now - s_last_poll_ms < 400u) return;
    s_last_poll_ms = now;

    bool inserted = picocalc_sd_card_inserted();
    if (inserted != s_last_cd) {
        s_last_cd = inserted;
        if (inserted) {
            if (vos_fs_mount() == VOS_FS_OK) {
                (void)vos_fs_ensure_layout();
            }
        } else {
            vos_fs_unmount();
        }
    }
}

vos_fs_err_t vos_fs_open(const char *path, uint32_t flags, vos_file_t **out_file) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_file) return VOS_FS_ERR_INVALID_PATH;

    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;

    struct vos_file *slot = NULL;
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (!s_files[i].in_use) {
            slot = &s_files[i];
            break;
        }
    }
    if (!slot) return VOS_FS_ERR_IO;

    BYTE mode = 0;
    if (flags & VOS_FS_READ)  mode |= FA_READ;
    if (flags & VOS_FS_WRITE) mode |= FA_WRITE;
    if (flags & VOS_FS_APPEND) {
        mode |= FA_OPEN_APPEND | FA_WRITE;
    } else if ((flags & VOS_FS_CREATE) && (flags & VOS_FS_TRUNC)) {
        mode |= FA_CREATE_ALWAYS;
    } else if (flags & VOS_FS_CREATE) {
        mode |= FA_OPEN_ALWAYS;
    } else {
        mode |= FA_OPEN_EXISTING;
    }

    FRESULT fr = f_open(&slot->fil, norm, mode);
    if (fr != FR_OK) return map_fresult(fr);

    slot->in_use = true;
    *out_file = slot;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_read(vos_file_t *file, void *buf, size_t len, size_t *out_read) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->in_use) return VOS_FS_ERR_IO;

    UINT br = 0;
    FRESULT fr = f_read(&file->fil, buf, (UINT)len, &br);
    if (out_read) *out_read = (size_t)br;
    return map_fresult(fr);
}

vos_fs_err_t vos_fs_write(vos_file_t *file, const void *buf, size_t len, size_t *out_written) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->in_use) return VOS_FS_ERR_IO;

    UINT bw = 0;
    FRESULT fr = f_write(&file->fil, buf, (UINT)len, &bw);
    if (out_written) *out_written = (size_t)bw;
    if (fr != FR_OK) return map_fresult(fr);
    if (bw < len) return VOS_FS_ERR_NO_SPACE;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_seek(vos_file_t *file, uint32_t offset) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!file || !file->in_use) return VOS_FS_ERR_IO;
    return map_fresult(f_lseek(&file->fil, (FSIZE_t)offset));
}

vos_fs_err_t vos_fs_close(vos_file_t *file) {
    if (!file || !file->in_use) return VOS_FS_OK;
    FRESULT fr = f_close(&file->fil);
    file->in_use = false;
    return map_fresult(fr);
}

vos_fs_err_t vos_fs_opendir(const char *path, vos_dir_t **out_dir) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_dir) return VOS_FS_ERR_INVALID_PATH;

    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;

    struct vos_dir *slot = NULL;
    for (int i = 0; i < MAX_OPEN_DIRS; i++) {
        if (!s_dirs[i].in_use) {
            slot = &s_dirs[i];
            break;
        }
    }
    if (!slot) return VOS_FS_ERR_IO;

    FRESULT fr = f_opendir(&slot->dir, norm);
    if (fr != FR_OK) return map_fresult(fr);

    slot->in_use = true;
    *out_dir = slot;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_readdir(vos_dir_t *dir, vos_fs_dirent_t *out_entry, bool *out_has_entry) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!dir || !dir->in_use || !out_entry || !out_has_entry) return VOS_FS_ERR_IO;

    FILINFO fno;
    FRESULT fr = f_readdir(&dir->dir, &fno);
    if (fr != FR_OK) return map_fresult(fr);

    if (fno.fname[0] == '\0') {
        *out_has_entry = false;
        return VOS_FS_OK;
    }

    snprintf(out_entry->name, sizeof(out_entry->name), "%s", fno.fname);
    out_entry->is_dir = (fno.fattrib & AM_DIR) != 0;
    out_entry->size = out_entry->is_dir ? 0u : (uint32_t)fno.fsize;
    *out_has_entry = true;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_closedir(vos_dir_t *dir) {
    if (!dir || !dir->in_use) return VOS_FS_OK;
    FRESULT fr = f_closedir(&dir->dir);
    dir->in_use = false;
    return map_fresult(fr);
}

vos_fs_err_t vos_fs_stat(const char *path, vos_fs_stat_t *out_stat) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_stat) return VOS_FS_ERR_INVALID_PATH;

    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;

    if (strcmp(norm, "/") == 0) {
        out_stat->is_dir = true;
        out_stat->size = 0;
        return VOS_FS_OK;
    }

    FILINFO fno;
    FRESULT fr = f_stat(norm, &fno);
    if (fr != FR_OK) return map_fresult(fr);

    out_stat->is_dir = (fno.fattrib & AM_DIR) != 0;
    out_stat->size = out_stat->is_dir ? 0u : (uint32_t)fno.fsize;
    return VOS_FS_OK;
}

vos_fs_err_t vos_fs_mkdir(const char *path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;
    return map_fresult(f_mkdir(norm));
}

vos_fs_err_t vos_fs_remove(const char *path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    char norm[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(path, norm, sizeof(norm));
    if (err != VOS_FS_OK) return err;
    return map_fresult(f_unlink(norm));
}

vos_fs_err_t vos_fs_rename(const char *old_path, const char *new_path) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    char norm_old[VOS_FS_MAX_PATH], norm_new[VOS_FS_MAX_PATH];
    vos_fs_err_t err = vos_fs_normalize_path(old_path, norm_old, sizeof(norm_old));
    if (err != VOS_FS_OK) return err;
    err = vos_fs_normalize_path(new_path, norm_new, sizeof(norm_new));
    if (err != VOS_FS_OK) return err;
    return map_fresult(f_rename(norm_old, norm_new));
}

vos_fs_err_t vos_fs_space_info(vos_fs_space_t *out_space) {
    if (!s_mounted) return VOS_FS_ERR_NO_MEDIA;
    if (!out_space) return VOS_FS_ERR_INVALID_PATH;

    DWORD free_clust = 0;
    FATFS *fs = NULL;
    FRESULT fr = f_getfree("", &free_clust, &fs);
    if (fr != FR_OK || !fs) return map_fresult(fr);

    uint64_t total_sect = (uint64_t)(fs->n_fatent - 2u) * (uint64_t)fs->csize;
    uint64_t free_sect  = (uint64_t)free_clust * (uint64_t)fs->csize;
    out_space->total_bytes = total_sect * 512u;
    out_space->free_bytes  = free_sect * 512u;
    return VOS_FS_OK;
}

DWORD get_fattime(void) {
    return (DWORD)vos_time_fat_timestamp();
}
