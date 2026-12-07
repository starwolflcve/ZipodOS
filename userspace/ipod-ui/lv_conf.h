/*
 * Configuration de LVGL pour ipodOS (iPod touch 5).
 * Seules les options qui diffèrent des valeurs par défaut sont ici
 * (lv_conf_internal.h complète le reste).
 */
#ifndef LV_CONF_H
#define LV_CONF_H

/* Écran 32 bits (framebuffer XRGB8888 de l'iPod et de QEMU) */
#define LV_COLOR_DEPTH 32

/* Mémoire et chaînes : la libc (512 Mo de RAM, pas besoin d'un tas dédié) */
#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

/* Écran Retina de 326 pixels par pouce, rafraîchi jusqu'à 60 images/s */
#define LV_DPI_DEF 326
#define LV_DEF_REFR_PERIOD 16

/* Rendu logiciel : le GPU PowerVR SGX543MP2 n'a pas de pilote libre */
#define LV_USE_DRAW_SW 1
#define LV_USE_DRAW_SW_ASM LV_DRAW_SW_ASM_NONE

#define LV_USE_OS LV_OS_NONE

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 0              /* journal envoyé par main.c (log_cb) */

/* Polices : Inter (TrueType, accents) + Montserrat intégrée pour les icônes */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_FILE_SUPPORT 0
#define LV_TINY_TTF_CACHE_GLYPH_CNT 512

/* Images PNG (icônes d'applications, /usr/share/ipod-ui/icons) */
#define LV_USE_LODEPNG 1

#ifdef IPOD_SIM
/* Simulateur sur ordinateur : écran et entrées par SDL3 (userspace/sim/hal-sim.c) */
#define LV_USE_LINUX_FBDEV 0
#define LV_USE_EVDEV 0
#else
/* Pilotes Linux : framebuffer et événements d'entrée (tactile) */
#define LV_USE_LINUX_FBDEV 1
#define LV_LINUX_FBDEV_BSD 0
#define LV_LINUX_FBDEV_RENDER_MODE LV_DISPLAY_RENDER_MODE_PARTIAL
#define LV_LINUX_FBDEV_BUFFER_COUNT 0
#define LV_LINUX_FBDEV_BUFFER_SIZE 120
#define LV_USE_EVDEV 1
#endif

#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1

#endif /* LV_CONF_H */
