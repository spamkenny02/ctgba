/* nshvc/nshvc.h (GBA override): Types matching native/ct video/picture.h + sound driver. */
#ifndef GBA_NSHVC_SHIM_H
#define GBA_NSHVC_SHIM_H

#include <stddef.h>
#include <stdint.h>

typedef uint32_t nshvc_tiles;
typedef uint32_t nshvc_map;

typedef struct nshvc_map_entry {
    uint16_t tile;
    uint8_t  palette;
    uint8_t  priority;
    uint8_t  hflip;
    uint8_t  vflip;
} nshvc_map_entry;

typedef struct nshvc_window {
    int32_t left;
    int32_t right;
} nshvc_window;

/* Window enable/invert bitflags used by picture.window_use[] */
#define NSHVC_WIN1          (1u << 0)
#define NSHVC_WIN1_INVERT   (1u << 1)
#define NSHVC_WIN1_OUT      (1u << 1)
#define NSHVC_WIN2          (1u << 2)
#define NSHVC_WIN2_INVERT   (1u << 3)
#define NSHVC_WIN2_OUT      (1u << 3)
#define NSHVC_WIN_OR        (0u << 4)
#define NSHVC_WIN_AND       (1u << 4)
#define NSHVC_WIN_XOR       (2u << 4)
#define NSHVC_WIN_XNOR      (3u << 4)

typedef struct nshvc_input {
    uint32_t buttons;
    int32_t  pointer_x;
    int32_t  pointer_y;
    uint8_t  pointer_down;
} nshvc_input;

typedef enum nshvc_line_field {
    NSHVC_LINE_NONE = 0,
    NSHVC_LINE_SCROLL_X,
    NSHVC_LINE_SCROLL_X_END = NSHVC_LINE_SCROLL_X + 4,
    NSHVC_LINE_SCROLL_Y,
    NSHVC_LINE_SCROLL_Y_END = NSHVC_LINE_SCROLL_Y + 4,
    NSHVC_LINE_SCROLL_X_SUB,
    NSHVC_LINE_SCROLL_Y_SUB,
    NSHVC_LINE_WIN1_LEFT,
    NSHVC_LINE_WIN1_RIGHT,
    NSHVC_LINE_WIN2_LEFT,
    NSHVC_LINE_WIN2_RIGHT,
    NSHVC_LINE_WIN_1_LEFT = NSHVC_LINE_WIN1_LEFT,
    NSHVC_LINE_WIN_1_RIGHT = NSHVC_LINE_WIN1_RIGHT,
    NSHVC_LINE_WIN_2_LEFT = NSHVC_LINE_WIN2_LEFT,
    NSHVC_LINE_WIN_2_RIGHT = NSHVC_LINE_WIN2_RIGHT,
    NSHVC_LINE_BACKDROP,
    NSHVC_LINE_FIXED,
    NSHVC_LINE_FIXED_COLOUR = NSHVC_LINE_FIXED,
    NSHVC_LINE_MODE,
    NSHVC_LINE_BG3_PRIORITY,
    NSHVC_LINE_MAIN,
    NSHVC_LINE_SUB,
    NSHVC_LINE_SPRITES_MAIN,
    NSHVC_LINE_SPRITES_SUB,
    NSHVC_LINE_MASK_MAIN,
    NSHVC_LINE_MASK_SUB,
    NSHVC_LINE_PREVENT,
    NSHVC_LINE_SUBTRACT,
    NSHVC_LINE_HALF,
    NSHVC_LINE_USE_FIXED,
    NSHVC_LINE_BLEND_LAYERS,
    NSHVC_LINE_MOSAIC,
    NSHVC_LINE_CLIP,
    NSHVC_LINE_BRIGHTNESS,
    NSHVC_LINE_COUNT
} nshvc_line_field;

size_t nshvc_music_receive(void *out, size_t max_bytes);
size_t nshvc_save_read(const char *slot, void *out, size_t max_bytes);
int    nshvc_save_write(const char *slot, const void *data, size_t bytes);
int    nshvc_save_delete(const char *slot);

#endif /* GBA_NSHVC_SHIM_H */
