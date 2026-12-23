// Settings for LVGL: memory, picture formats, fonts, and the drivers for the display and the touch panel.
// Everything that is not listed here keeps LVGL's default.

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_XRGB8888
// Memory for widgets, fonts and pictures. One decoded 1024 x 1024 thumbnail takes 4 MB, and twice that while decoding.
#define LV_MEM_SIZE (32U * 1024U * 1024U)
// Hebrew needs right-to-left text. The direction is detected per label.
#define LV_USE_BIDI 1
#define LV_USE_LODEPNG 1
// Decoded pictures are kept, because a list draws its thumbnails again with every step it scrolls.
#define LV_CACHE_DEF_SIZE (8U * 1024U * 1024U)
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 64
#define LV_USE_QRCODE 1
#define LV_USE_GIF 1
// Without the dot, which would split "0.4 mm" across lines.
#define LV_TXT_BREAK_CHARS " ,;:-_)}"
#define LV_USE_FS_STDIO 1
#define LV_FS_STDIO_LETTER 'A'
#define LV_FS_STDIO_PATH ""
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_FILE_SUPPORT 1
#define LV_TINY_TTF_CACHE_GLYPH_CNT 48
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_USE_LINUX_FBDEV 1
#define LV_LINUX_FBDEV_RENDER_MODE LV_DISPLAY_RENDER_MODE_PARTIAL
#define LV_LINUX_FBDEV_BUFFER_SIZE 32
#define LV_USE_EVDEV 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

#endif
