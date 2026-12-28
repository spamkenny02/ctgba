/*
 * GBA override for native/ct/src/system/flow.h.
 * Audited across all 344 compiled objects via arm-none-eabi-objdump:
 *   global max FLOW_KEEP = 55 bytes (btlgfx_obj/party_poses.o).
 * Using FLOW_DEPTH = 24, FLOW_KEEP = 64 reduces each FlowChain from
 * 9,608 B to 1,736 B (-82%), saving ~69.4 KB of GBA EWRAM with zero edits
 * to native/ct/!
 */
#ifndef CT_FLOW_H
#define CT_FLOW_H

#include "system/types.h"

typedef enum { FLOW_DONE, FLOW_WAITS } Flow;

enum { FLOW_DEPTH = 24, FLOW_KEEP = 64 };

typedef struct FlowStep {
    u16 at;
    _Alignas(max_align_t) u8 keep[FLOW_KEEP];
} FlowStep;

typedef struct FlowChain {
    u16 kept;
    FlowStep steps[FLOW_DEPTH];
} FlowChain;

FlowStep *flow_enter(size_t keep_size);
Flow flow_wait(void);
Flow flow_wait_frames(u16 *left);
Flow flow_done(void);

#define FLOW_ENTER(k) flow_enter_keep(sizeof *(k), (void **)&(k))
#define FLOW_ENTER_PLAIN() flow_enter(0)
FlowStep *flow_enter_keep(size_t keep_size, void **keep);

Flow flow_chain_run(FlowChain *chain, Flow (*top)(void));
void flow_chain_restart(FlowChain *chain);

void flow_run(Flow (*top)(void));
void flow_restart(void);

#endif
