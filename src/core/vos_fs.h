#ifndef VOS_FS_H
#define VOS_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOS_FS_MAX_PATH 256
#define VOS_FS_MAX_NAME 256

typedef enum {
    VOS_FS_OK = 0,
    VOS_FS_ERR_NO_MEDIA,
    VOS_FS_ERR_NOT_FOUND,
    VOS_FS_ERR_EXISTS,
    VOS_FS_ERR_INVALID_PATH,
    VOS_FS_ERR_IS_DIR,
    VOS_FS_ERR_NOT_DIR,
    VOS_FS_ERR_NO_SPACE,
    VOS_FS_ERR_IO
} vos_fs_err_t;

enum {
    VOS_FS_READ   = 1u << 0,
    VOS_FS_WRITE  = 1u << 1,
    VOS_FS_CREATE = 1u << 2,
    VOS_FS_TRUNC  = 1u << 3,
    VOS_FS_APPEND = 1u << 4
};

typedef struct {
    uint32_t size;
    bool is_dir;
} vos_fs_stat_t;

typedef struct {
    char name[VOS_FS_MAX_NAME];
    uint32_t size;
    bool is_dir;
} vos_fs_dirent_t;

typedef struct {
    uint64_t total_bytes;
    uint64_t free_bytes;
} vos_fs_space_t;

typedef struct vos_file vos_file_t;
typedef struct vos_dir  vos_dir_t;

/* Lifecycle & mount management */
vos_fs_err_t vos_fs_init(const char *sim_root);
vos_fs_err_t vos_fs_mount(void);
void         vos_fs_unmount(void);
bool         vos_fs_is_mounted(void);
void         vos_fs_poll(void);

/* Shared helpers (Storage Root normalization & directory layout) */
vos_fs_err_t vos_fs_normalize_path(const char *in_path, char *out_path, size_t out_size);
vos_fs_err_t vos_fs_ensure_layout(void);

/* File operations */
vos_fs_err_t vos_fs_open(const char *path, uint32_t flags, vos_file_t **out_file);
vos_fs_err_t vos_fs_read(vos_file_t *file, void *buf, size_t len, size_t *out_read);
vos_fs_err_t vos_fs_write(vos_file_t *file, const void *buf, size_t len, size_t *out_written);
vos_fs_err_t vos_fs_seek(vos_file_t *file, uint32_t offset);
vos_fs_err_t vos_fs_close(vos_file_t *file);

/* Directory & metadata operations */
vos_fs_err_t vos_fs_opendir(const char *path, vos_dir_t **out_dir);
vos_fs_err_t vos_fs_readdir(vos_dir_t *dir, vos_fs_dirent_t *out_entry, bool *out_has_entry);
vos_fs_err_t vos_fs_closedir(vos_dir_t *dir);
vos_fs_err_t vos_fs_stat(const char *path, vos_fs_stat_t *out_stat);
vos_fs_err_t vos_fs_mkdir(const char *path);
vos_fs_err_t vos_fs_remove(const char *path);
vos_fs_err_t vos_fs_rename(const char *old_path, const char *new_path);
vos_fs_err_t vos_fs_space_info(vos_fs_space_t *out_space);

#endif /* VOS_FS_H */
