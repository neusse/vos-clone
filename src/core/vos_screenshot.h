#ifndef VOS_SCREENSHOT_H
#define VOS_SCREENSHOT_H

#include "core/vos_fs.h"

#include <stddef.h>
#include <stdint.h>

/* Save an RGB565 framebuffer (w x h) to a standard 24-bit bottom-up BMP file
 * under /Images/ on the Storage Root. Writes the chosen path to out_path (optional). */
vos_fs_err_t vos_screenshot_save(const uint16_t *fb, int width, int height,
                                 char *out_path, size_t out_path_size);

#endif /* VOS_SCREENSHOT_H */
