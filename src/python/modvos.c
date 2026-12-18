/* Built-in `import vos` MicroPython C module for V OS */
#include "py/runtime.h"
#include "py/obj.h"
#include "py/objstr.h"

#include "core/vos_fs.h"
#ifndef VOS_TESTS
#include "hal/hal.h"
#include "core/vos_net.h"
#include "gui/wm.h"
#endif

#include <stdio.h>
#include <string.h>

extern void vos_py_invoke_clear(void);
extern void vos_py_vm_hook(void);

/* vos.beep(freq_hz, duration_ms=50) */
static mp_obj_t mod_vos_beep(size_t n_args, const mp_obj_t *args) {
    mp_int_t freq = mp_obj_get_int(args[0]);
    mp_int_t ms   = (n_args >= 2) ? mp_obj_get_int(args[1]) : 50;
    if (freq < 0) freq = 0;
    if (ms < 0) ms = 0;
    if (ms > 2000) ms = 2000;
#ifndef VOS_TESTS
    hal_beep((uint32_t)freq, (uint32_t)ms);
#endif
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(mod_vos_beep_obj, 1, 2, mod_vos_beep);

/* vos.millis() -> int */
static mp_obj_t mod_vos_millis(void) {
#ifndef VOS_TESTS
    return mp_obj_new_int_from_uint(hal_millis());
#else
    return mp_obj_new_int(0);
#endif
}
static MP_DEFINE_CONST_FUN_OBJ_0(mod_vos_millis_obj, mod_vos_millis);

/* vos.sleep_ms(ms) -> yields cleanly and checks Ctrl+C */
static mp_obj_t mod_vos_sleep_ms(mp_obj_t ms_obj) {
    mp_int_t ms = mp_obj_get_int(ms_obj);
    if (ms < 0) ms = 0;
    if (ms > 10000) ms = 10000;
#ifndef VOS_TESTS
    uint32_t end = hal_millis() + (uint32_t)ms;
    while ((int32_t)(end - hal_millis()) > 0) {
        hal_sleep_ms(5);
        vos_py_vm_hook();
        mp_handle_pending(true);
    }
#endif
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_sleep_ms_obj, mod_vos_sleep_ms);

/* vos.time() -> (year, month, day, hour, min, sec) or None */
static mp_obj_t mod_vos_time(void) {
#ifndef VOS_TESTS
    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        mp_obj_t items[6] = {
            mp_obj_new_int(dt.year),
            mp_obj_new_int(dt.month),
            mp_obj_new_int(dt.day),
            mp_obj_new_int(dt.hour),
            mp_obj_new_int(dt.min),
            mp_obj_new_int(dt.sec),
        };
        return mp_obj_new_tuple(6, items);
    }
#endif
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(mod_vos_time_obj, mod_vos_time);

/* vos.battery() -> (percent, charging) */
static mp_obj_t mod_vos_battery(void) {
    int pct = -1;
    bool chg = false;
#ifndef VOS_TESTS
    vos_hw_info_t hw;
    hal_get_hw_info(&hw);
    pct = hw.battery_percent;
    chg = hw.battery_charging;
#endif
    mp_obj_t items[2] = { mp_obj_new_int(pct), mp_obj_new_bool(chg) };
    return mp_obj_new_tuple(2, items);
}
static MP_DEFINE_CONST_FUN_OBJ_0(mod_vos_battery_obj, mod_vos_battery);

/* vos.wifi() -> (connected, status_or_ip) */
static mp_obj_t mod_vos_wifi(void) {
    bool conn = false;
    const char *txt = "N/A";
#ifndef VOS_TESTS
    conn = (vos_net_wifi_state() == VOS_WIFI_CONNECTED);
    txt  = vos_net_status_text();
#endif
    mp_obj_t items[2] = { mp_obj_new_bool(conn), mp_obj_new_str(txt, strlen(txt)) };
    return mp_obj_new_tuple(2, items);
}
static MP_DEFINE_CONST_FUN_OBJ_0(mod_vos_wifi_obj, mod_vos_wifi);

/* vos.ls(path="/") -> list[str] */
static mp_obj_t mod_vos_ls(size_t n_args, const mp_obj_t *args) {
    const char *path = (n_args >= 1) ? mp_obj_str_get_str(args[0]) : "/";
    mp_obj_t list = mp_obj_new_list(0, NULL);
    vos_dir_t *d = NULL;
    if (vos_fs_opendir(path, &d) != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("cannot open directory"));
    }
    vos_fs_dirent_t ent;
    bool has = false;
    while (vos_fs_readdir(d, &ent, &has) == VOS_FS_OK && has) {
        char name[VOS_FS_MAX_NAME + 2];
        if (ent.is_dir) {
            snprintf(name, sizeof(name), "%s/", ent.name);
        } else {
            snprintf(name, sizeof(name), "%s", ent.name);
        }
        mp_obj_list_append(list, mp_obj_new_str(name, strlen(name)));
    }
    vos_fs_closedir(d);
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(mod_vos_ls_obj, 0, 1, mod_vos_ls);

/* vos.read(path) -> str */
static mp_obj_t mod_vos_read(mp_obj_t path_obj) {
    const char *path = mp_obj_str_get_str(path_obj);
    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) != VOS_FS_OK || st.is_dir) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("file not found"));
    }
    if (st.size > 65536u) {
        mp_raise_ValueError(MP_ERROR_TEXT("file too large (>64KB)"));
    }
    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_READ, &f) != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("cannot open file"));
    }
    char *buf = m_new(char, st.size + 1u);
    size_t n = 0;
    vos_fs_err_t err = vos_fs_read(f, buf, st.size, &n);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        m_del(char, buf, st.size + 1u);
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("read failed"));
    }
    mp_obj_t res = mp_obj_new_str(buf, n);
    m_del(char, buf, st.size + 1u);
    return res;
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_read_obj, mod_vos_read);

/* vos.write(path, text) -> int bytes written */
static mp_obj_t mod_vos_write(mp_obj_t path_obj, mp_obj_t data_obj) {
    const char *path = mp_obj_str_get_str(path_obj);
    size_t len = 0;
    const char *data = mp_obj_str_get_data(data_obj, &len);
    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("cannot write file"));
    }
    size_t written = 0;
    vos_fs_err_t err = vos_fs_write(f, data, len, &written);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("write failed"));
    }
    return mp_obj_new_int_from_uint(written);
}
static MP_DEFINE_CONST_FUN_OBJ_2(mod_vos_write_obj, mod_vos_write);

/* vos.rm(path) */
static mp_obj_t mod_vos_rm(mp_obj_t path_obj) {
    const char *path = mp_obj_str_get_str(path_obj);
    if (vos_fs_remove(path) != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("remove failed"));
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_rm_obj, mod_vos_rm);

/* vos.mkdir(path) */
static mp_obj_t mod_vos_mkdir(mp_obj_t path_obj) {
    const char *path = mp_obj_str_get_str(path_obj);
    if (vos_fs_mkdir(path) != VOS_FS_OK) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("mkdir failed"));
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_mkdir_obj, mod_vos_mkdir);

/* vos.clear() */
static mp_obj_t mod_vos_clear(void) {
    vos_py_invoke_clear();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(mod_vos_clear_obj, mod_vos_clear);

/* vos.theme(index) */
static mp_obj_t mod_vos_theme(mp_obj_t idx_obj) {
    mp_int_t idx = mp_obj_get_int(idx_obj);
#ifndef VOS_TESTS
    wm_set_theme((int)idx);
#else
    (void)idx;
#endif
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_theme_obj, mod_vos_theme);

/* vos.open_app(app_id) */
static mp_obj_t mod_vos_open_app(mp_obj_t id_obj) {
    const char *id = mp_obj_str_get_str(id_obj);
#ifndef VOS_TESTS
    bool ok = (wm_open_app(id) != NULL);
    return mp_obj_new_bool(ok);
#else
    (void)id;
    return mp_const_false;
#endif
}
static MP_DEFINE_CONST_FUN_OBJ_1(mod_vos_open_app_obj, mod_vos_open_app);

static const mp_rom_map_elem_t mod_vos_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_vos) },
    { MP_ROM_QSTR(MP_QSTR_beep),     MP_ROM_PTR(&mod_vos_beep_obj) },
    { MP_ROM_QSTR(MP_QSTR_millis),   MP_ROM_PTR(&mod_vos_millis_obj) },
    { MP_ROM_QSTR(MP_QSTR_sleep_ms), MP_ROM_PTR(&mod_vos_sleep_ms_obj) },
    { MP_ROM_QSTR(MP_QSTR_time),     MP_ROM_PTR(&mod_vos_time_obj) },
    { MP_ROM_QSTR(MP_QSTR_battery),  MP_ROM_PTR(&mod_vos_battery_obj) },
    { MP_ROM_QSTR(MP_QSTR_wifi),     MP_ROM_PTR(&mod_vos_wifi_obj) },
    { MP_ROM_QSTR(MP_QSTR_ls),       MP_ROM_PTR(&mod_vos_ls_obj) },
    { MP_ROM_QSTR(MP_QSTR_read),     MP_ROM_PTR(&mod_vos_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_write),    MP_ROM_PTR(&mod_vos_write_obj) },
    { MP_ROM_QSTR(MP_QSTR_rm),       MP_ROM_PTR(&mod_vos_rm_obj) },
    { MP_ROM_QSTR(MP_QSTR_mkdir),    MP_ROM_PTR(&mod_vos_mkdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_clear),    MP_ROM_PTR(&mod_vos_clear_obj) },
    { MP_ROM_QSTR(MP_QSTR_theme),    MP_ROM_PTR(&mod_vos_theme_obj) },
    { MP_ROM_QSTR(MP_QSTR_open_app), MP_ROM_PTR(&mod_vos_open_app_obj) },
};
static MP_DEFINE_CONST_DICT(mod_vos_globals, mod_vos_globals_table);

const mp_obj_module_t vos_py_module = {
    .base    = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&mod_vos_globals,
};

MP_REGISTER_MODULE(MP_QSTR_vos, vos_py_module);
