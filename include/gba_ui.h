/* gba_ui.h: Crisp 8x8 BG2 overlay (title menu, dialog, status menu, ATB battle). */
#ifndef CT_GBA_UI_H
#define CT_GBA_UI_H

#include "gba_platform.h"
#include "gba_save.h"

void gba_ui_init(void);
void gba_ui_clear(void);
void gba_ui_put_str(u32 col, u32 row, const char *s);
void gba_ui_box(u32 col, u32 row, u32 w, u32 h);
void gba_ui_dialog(const char *l1, const char *l2, const char *l3);
void gba_ui_title_credit(u8 page);
void gba_ui_title_menu(bool has_save, u8 cursor);
void gba_ui_menu(const GbaSaveData *s, u16 place_id, u8 song_id, bool music_paused,
                 u8 place_slot, u8 place_count, u8 cursor, const char *msg);
void gba_ui_battle(const GbaSaveData *s, u8 active_hero, u8 atb_pct, u8 cmd_cursor,
                   s16 e0_hp, s16 e1_hp, const char *status_line);

#endif /* CT_GBA_UI_H */
