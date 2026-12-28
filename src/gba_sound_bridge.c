/*
 * gba_sound_bridge.c: Single-core message queue & state stubs connecting
 * native/ct/src/sound/driver/ to the GBA main loop (no second thread).
 */
#include "gba_platform.h"
#include "nshvc/nshvc.h"
#include "sound/message.h"
#include "sound/sound_state.h"
#include "sound/synth.h"
#include <string.h>

#define MSG_QUEUE_CAP 16u

static SoundMessage s_queue[MSG_QUEUE_CAP];
static u8 s_head;
static u8 s_tail;
static u16 s_msg_num;

_Atomic SoundAnswer sound_answer;

size_t nshvc_music_receive(void *out, size_t max_bytes)
{
    if (s_head == s_tail || max_bytes < sizeof(SoundMessage)) {
        return 0u;
    }
    memcpy(out, &s_queue[s_head], sizeof(SoundMessage));
    s_head = (u8)((s_head + 1u) & (MSG_QUEUE_CAP - 1u));
    return sizeof(SoundMessage);
}

static void enqueue_msg(SoundMessage m)
{
    u8 next = (u8)((s_tail + 1u) & (MSG_QUEUE_CAP - 1u));
    if (next == s_head) {
        return;
    }
    m.number = ++s_msg_num;
    s_queue[s_tail] = m;
    s_tail = next;
}

void gba_sound_start_driver(void)
{
    s_head = s_tail = 0;
    s_msg_num = 0;
    SoundMessage m = { .kind = MESSAGE_START };
    enqueue_msg(m);
}

void gba_sound_play_song(u8 song_id)
{
    SoundMessage m = { .kind = MESSAGE_SONG, .sound = song_id };
    enqueue_msg(m);
}

void gba_sound_set_volume(u8 vol)
{
    SoundMessage m = { .kind = MESSAGE_VOLUME, .layers = ALL_LAYERS, .value = vol, .ticks = 0 };
    enqueue_msg(m);
}

void sound_state_hold(u16 number) { (void)number; }
void sound_state_take_up(void) {}

/* Single-core ARM7TDMI atomic helper for 8-byte SoundAnswer store in driver/main.c. */
void __atomic_store_8(volatile void *ptr, uint64_t val, int memorder)
{
    (void)memorder;
    u16 ime = *(volatile u16 *)0x04000208u;
    *(volatile u16 *)0x04000208u = 0;
    *(volatile uint64_t *)ptr = val;
    *(volatile u16 *)0x04000208u = ime;
}
