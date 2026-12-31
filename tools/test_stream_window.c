/* Host differential check for the GBA field streamer's visible strips. */
#include <assert.h>
#include <stdio.h>
#include "gba_stream_window.h"

static void check(StreamWindow old, StreamWindow now)
{
    for (int y = now.top; y < now.bottom; ++y) {
        int begin = now.left, end = now.right;
        stream_strip(old, y, &begin, &end);
        for (int x = now.left; x < now.right; ++x) {
            int overlap = x >= old.left && x < old.right && y >= old.top && y < old.bottom;
            assert((x >= begin && x < end) == !overlap);
        }
    }
}

int main(void)
{
    unsigned cases = 0;
    for (int x = -16; x < 16; x += 8) {
        for (int y = -16; y < 16; y += 8) {
            StreamWindow old = stream_window(x, y);
            for (int dx = -320; dx <= 320; dx += 8) {
                for (int dy = -240; dy <= 240; dy += 8) {
                    StreamWindow now = stream_window(x + dx, y + dy);
                    check(old, now);
                    check((StreamWindow){0}, now);
                    cases += 2;
                }
            }
        }
    }
    printf("[PASS] %u scrolling and invalidation cases\n", cases);
}
