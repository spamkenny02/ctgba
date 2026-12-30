#ifndef GBA_STREAM_WINDOW_H
#define GBA_STREAM_WINDOW_H

/* Unwrapped metatile coordinates. The extra margin is the same as the
 * 32x22 cell window in the original GBA streamer. */
typedef struct {
    int left, top, right, bottom;
} StreamWindow;

static inline StreamWindow stream_window(int sx, int sy)
{
    int left = sx >> 4, top = sy >> 4;
    return (StreamWindow){left, top, left + 16 + ((sx >> 3) & 1),
                           top + 11 + ((sy >> 3) & 1)};
}

/* Width is either 16 or 17. An overlapping previous window cannot
 * leave both a left and a right strip exposed on the same row. */
static inline void stream_strip(StreamWindow old, int row, int *begin, int *end)
{
    if (row < old.top || row >= old.bottom) { return; }
    if (*begin >= old.left) {
        if (*begin < old.right) { *begin = old.right; }
    } else if (*end > old.left) {
        *end = old.left;
    }
}
#endif
