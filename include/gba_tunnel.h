#ifndef GBA_TUNNEL_H
#define GBA_TUNNEL_H

#include "gba_platform.h"

typedef struct {
    s16 pa, pb, pc, pd;
    s32 x, y;
} TunnelLine;

typedef struct {
    TunnelLine line[GBA_SCREEN_HEIGHT + 1];
    u16 iris[GBA_SCREEN_HEIGHT + 1];
    u16 palette[160];
    u16 inside, outside, display;
} TunnelPage;

/* The quarter-star is uploaded before the first pair of line tables is built. */
typedef union {
    u16 star[256][16];
    struct {
        TunnelPage page[2];
        volatile unsigned front;
        unsigned frame;
    } scan;
} TunnelScratch;

TunnelScratch *gba_tunnel_scratch(void);
void gba_tunnel_publish(bool first);
void gba_tunnel_leave(void);

#endif
