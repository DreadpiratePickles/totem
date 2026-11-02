/**
 * Minimal LVGL 9.6 configuration for the TOTEM host simulator (Task 1).
 * Everything not set here falls back to LVGL's defaults (lv_conf_internal.h).
 * Task 9 will enable the SDL driver / display settings as needed.
 */
#if 1 /* enable this config */

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_XRGB8888
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_STRING LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (256 * 1024U)

#endif /* LV_CONF_H */
#endif /* end of enable */
