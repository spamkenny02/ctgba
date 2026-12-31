/*
 * gba_ui.c: Self-contained 8x8 bitmap font + Chrono Trigger blue window overlay
 * on GBA BG2 (CharBlock 2, ScreenBlock 22, Palette bank 15).
 * Completely independent of the map's BG0/BG1 tiles and palettes.
 */
#include "gba_ui.h"
#include <string.h>
#include <tonc.h>

#define UI_CBB      2u
#define UI_SBB      22u
#define UI_PALBANK  15u

/* Special tiles in CharBlock 2:
 *   0 = transparent
 *   1 = solid dark blue fill
 *   2 = horizontal white border (top)
 *   3 = horizontal white border (bottom)
 *   4 = vertical white border (left)
 *   5 = vertical white border (right)
 *   6..9 = corners (TL, TR, BL, BR)
 *   16..16+47 = ASCII glyphs: space, A-Z, 0-9, : / - ! . , ( ) > <
 */
#define TILE_BLANK  0u
#define TILE_FILL   1u
#define TILE_TOP    2u
#define TILE_BOT    3u
#define TILE_LEFT   4u
#define TILE_RIGHT  5u
#define TILE_TL     6u
#define TILE_TR     7u
#define TILE_BL     8u
#define TILE_BR     9u
#define TILE_FONT   16u

/* Compact 5x7 glyphs centered in 8x8 (row bits, MSB left). */
static const u8 s_font_az[26][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
    {0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E}, /* S */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
};

static const u8 s_font_09[10][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
};

static const u8 s_font_sym[13][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x00,0x04,0x04,0x00,0x04,0x04,0x00}, /* : */
    {0x00,0x01,0x02,0x04,0x08,0x10,0x00}, /* / */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* - */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* ! */
    {0x00,0x00,0x00,0x00,0x00,0x04,0x04}, /* . */
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, /* , */
    {0x10,0x08,0x04,0x02,0x04,0x08,0x10}, /* > */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* < */
    {0x0E,0x11,0x02,0x04,0x04,0x00,0x04}, /* ? */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* + */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* ( */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* ) */
};

static void write_4bpp_tile(u32 tile_idx, const u8 rows[8])
{
    u32 *dst = (u32 *)&tile_mem[UI_CBB][tile_idx];
    for (u32 y = 0; y < 8u; y++) {
        u32 word = 0u;
        u8 bits = rows[y];
        for (u32 x = 0; x < 8u; x++) {
            /* Pixel 2 = white text, pixel 1 = dark blue background. */
            u32 c = ((bits >> (7u - x)) & 1u) ? 2u : 1u;
            word |= (c << (x * 4u));
        }
        dst[y] = word;
    }
}

static void write_solid_tile(u32 tile_idx, u8 colour_idx)
{
    u32 *dst = (u32 *)&tile_mem[UI_CBB][tile_idx];
    u32 word = (u32)colour_idx * 0x11111111u;
    for (u32 y = 0; y < 8u; y++) {
        dst[y] = word;
    }
}

static u16 se_val(u32 tile_idx)
{
    return (u16)(tile_idx | (UI_PALBANK << 12));
}

static u32 char_to_tile(char ch)
{
    if (ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    if (ch >= 'A' && ch <= 'Z') {
        return TILE_FONT + (u32)(ch - 'A');
    }
    if (ch >= '0' && ch <= '9') {
        return TILE_FONT + 26u + (u32)(ch - '0');
    }
    switch (ch) {
    case ' ': return TILE_FONT + 36u;
    case ':': return TILE_FONT + 37u;
    case '/': return TILE_FONT + 38u;
    case '-': return TILE_FONT + 39u;
    case '!': return TILE_FONT + 40u;
    case '.': return TILE_FONT + 41u;
    case ',': return TILE_FONT + 42u;
    case '>': return TILE_FONT + 43u;
    case '<': return TILE_FONT + 44u;
    case '?': return TILE_FONT + 45u;
    case '+': return TILE_FONT + 46u;
    case '(': return TILE_FONT + 47u;
    case ')': return TILE_FONT + 48u;
    default:  return TILE_FONT + 36u;
    }
}

static void fmt_u16(char *out, u32 val)
{
    char tmp[8];
    u32 n = 0;
    if (val == 0u) {
        out[0] = '0';
        out[1] = '\0';
        return;
    }
    while (val > 0u && n < 7u) {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    for (u32 i = 0; i < n; i++) {
        out[i] = tmp[n - 1u - i];
    }
    out[n] = '\0';
}

static bool title_ready;

void gba_ui_init(void)
{
    title_ready = false;
    /* Palette bank 15: 0=transparent, 1=Chrono deep blue, 2=crisp white, 3=light blue border. */
    pal_bg_mem[UI_PALBANK * 16u + 0u] = RGB15(0, 0, 0);
    pal_bg_mem[UI_PALBANK * 16u + 1u] = RGB15(2, 4, 14);
    pal_bg_mem[UI_PALBANK * 16u + 2u] = RGB15(31, 31, 31);
    pal_bg_mem[UI_PALBANK * 16u + 3u] = RGB15(14, 20, 31);

    write_solid_tile(TILE_BLANK, 0u);
    write_solid_tile(TILE_FILL, 1u);

    const u8 top[8]   = {0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00};
    const u8 bot[8]   = {0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF};
    const u8 left[8]  = {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xC0};
    const u8 right[8] = {0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03};
    const u8 tl[8]    = {0xFF,0xFF,0xC0,0xC0,0xC0,0xC0,0xC0,0xC0};
    const u8 tr[8]    = {0xFF,0xFF,0x03,0x03,0x03,0x03,0x03,0x03};
    const u8 bl[8]    = {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFF,0xFF};
    const u8 br[8]    = {0x03,0x03,0x03,0x03,0x03,0x03,0xFF,0xFF};

    write_4bpp_tile(TILE_TOP, top);
    write_4bpp_tile(TILE_BOT, bot);
    write_4bpp_tile(TILE_LEFT, left);
    write_4bpp_tile(TILE_RIGHT, right);
    write_4bpp_tile(TILE_TL, tl);
    write_4bpp_tile(TILE_TR, tr);
    write_4bpp_tile(TILE_BL, bl);
    write_4bpp_tile(TILE_BR, br);

    for (u32 i = 0; i < 26u; i++) {
        u8 rows[8] = {0};
        for (u32 y = 0; y < 7u; y++) {
            rows[y] = (u8)(s_font_az[i][y] << 1);
        }
        write_4bpp_tile(TILE_FONT + i, rows);
    }
    for (u32 i = 0; i < 10u; i++) {
        u8 rows[8] = {0};
        for (u32 y = 0; y < 7u; y++) {
            rows[y] = (u8)(s_font_09[i][y] << 1);
        }
        write_4bpp_tile(TILE_FONT + 26u + i, rows);
    }
    for (u32 i = 0; i < 13u; i++) {
        u8 rows[8] = {0};
        for (u32 y = 0; y < 7u; y++) {
            rows[y] = (u8)(s_font_sym[i][y] << 1);
        }
        write_4bpp_tile(TILE_FONT + 36u + i, rows);
    }

    REG_BG2CNT  = BG_CBB(UI_CBB) | BG_SBB(UI_SBB) | BG_4BPP | BG_REG_32x32 | BG_PRIO(0);
    REG_BG2HOFS = 0;
    REG_BG2VOFS = 0;
    gba_ui_clear();
}

void gba_ui_clear(void)
{
    u16 blank = se_val(TILE_BLANK);
    for (u32 i = 0; i < 32u * 32u; i++) {
        se_mem[UI_SBB][i] = blank;
    }
}

void gba_ui_put_str(u32 col, u32 row, const char *s)
{
    while (*s != '\0' && col < 30u) {
        se_mem[UI_SBB][row * 32u + col] = se_val(char_to_tile(*s));
        col++;
        s++;
    }
}

void gba_ui_box(u32 col, u32 row, u32 w, u32 h)
{
    for (u32 y = 0; y < h; y++) {
        for (u32 x = 0; x < w; x++) {
            u32 t = TILE_FILL;
            if (y == 0 && x == 0)          { t = TILE_TL; }
            else if (y == 0 && x == w - 1) { t = TILE_TR; }
            else if (y == h - 1 && x == 0) { t = TILE_BL; }
            else if (y == h - 1 && x == w - 1) { t = TILE_BR; }
            else if (y == 0)               { t = TILE_TOP; }
            else if (y == h - 1)           { t = TILE_BOT; }
            else if (x == 0)               { t = TILE_LEFT; }
            else if (x == w - 1)           { t = TILE_RIGHT; }
            se_mem[UI_SBB][(row + y) * 32u + (col + x)] = se_val(t);
        }
    }
}

void gba_ui_dialog(const char *l1, const char *l2, const char *l3)
{
    gba_ui_clear();
    gba_ui_box(1, 14, 28, 5);
    if (l1 != NULL) { gba_ui_put_str(2, 15, l1); }
    if (l2 != NULL) { gba_ui_put_str(2, 16, l2); }
    if (l3 != NULL) { gba_ui_put_str(2, 17, l3); }
}

/* Title only. Two 8x8 tiles per glyph. The 7x11 capitals have two-pixel
 * stems and a clear column between letters even on the original LCD. */
static const u8 title_rows[][11] = {
    {24,60,102,102,102,126,126,102,102,102,102}, /* A */
    {60,102,98,96,96,96,96,96,98,102,60},       /* C */
    {126,126,96,96,96,124,96,96,96,126,126},    /* E */
    {60,60,24,24,24,24,24,24,24,60,60},         /* I */
    {96,96,96,96,96,96,96,96,96,126,126},       /* L */
    {99,99,115,115,123,107,111,103,103,99,99},  /* N */
    {62,99,99,99,99,99,99,99,99,99,62},         /* O */
    {124,126,99,99,99,126,124,96,96,96,96},     /* P */
    {124,126,99,99,99,126,124,108,102,99,99},   /* R */
    {126,126,24,24,24,24,24,24,24,24,24},       /* T */
    {99,99,99,99,99,99,99,99,99,99,62},         /* U */
    {99,99,99,99,99,99,54,54,28,28,8},          /* V */
    {64,96,112,120,124,126,124,120,112,96,64},  /* cursor */
    {124,102,99,99,102,124,102,99,99,102,124},   /* B */
    {120,124,102,99,99,99,99,99,102,124,120},    /* D */
    {62,99,97,96,96,111,99,99,99,99,62},         /* G */
    {99,99,99,99,99,127,99,99,99,99,99},         /* H */
    {99,119,119,127,107,107,99,99,99,99,99},     /* M */
    {62,99,99,99,99,99,99,107,102,62,3},         /* Q */
    {62,99,96,96,112,62,7,3,3,99,62},            /* S */
    {99,99,99,54,54,28,8,8,8,8,8},              /* Y */
    {12,24,24,48,48,48,48,48,24,24,12},          /* ( */
    {48,24,24,12,12,12,12,12,24,24,48},          /* ) */
    {24,56,120,24,24,24,24,24,24,126,126},       /* 1 */
    {62,99,99,99,99,63,3,3,3,102,60},           /* 9 */
    {127,96,96,96,124,102,3,3,3,99,62},          /* 5 */
    {0,0,0,0,0,0,0,0,0,24,24},                  /* . */
    {0,0,0,0,0,0,0,0,24,24,48},                 /* , */
    {28,34,65,93,81,81,81,93,65,34,28},          /* copyright */
};
#define TITLE_GLYPH  65u

static void title_line(u32 row, const char *label, bool selected, bool credit)
{
    const char *letters = "ACEILNOPRTUV>BDGHMQSY()195.,@";
    u32 start = credit ? (30u - strlen(label)) / 2u : 7u;
    u16 bank = (credit ? 14u : UI_PALBANK) << 12;
    for (u32 col = 0; *label; col++, label++) {
        if (*label == ' ' || (*label == '>' && !selected)) { continue; }
        const char *at = strchr(letters, *label);
        if (!at) { continue; }
        u32 first = TITLE_GLYPH + 2u * (u32)(at - letters);
        u32 pos = row * 32u + start + col;
        se_mem[UI_SBB][pos] = bank | first;
        se_mem[UI_SBB][pos + 32u] = bank | (first + 1u);
    }
}

static void prepare_title_font(void)
{
    /* The menu shares CBB2 with the Field text canvas, so prepare it only
     * on entry, before the first scene starts. */
    if (!title_ready) {
        for (u32 i = 0; i < sizeof title_rows / sizeof title_rows[0]; i++) {
            u8 rows[16] = {0};
            for (u32 y = 0; y < 11u; y++) { rows[y + 2u] = title_rows[i][y] << 1; }
            write_4bpp_tile(TITLE_GLYPH + 2u * i, rows);
            write_4bpp_tile(TITLE_GLYPH + 2u * i + 1u, rows + 8);
        }
        title_ready = true;
    }
}

void gba_ui_title_credit(u8 page)
{
    gba_ui_clear();
    if (!page) { return; }
    prepare_title_font();
    pal_bg_mem[14 * 16 + 1] = RGB15(0, 0, 0);
    pal_bg_mem[14 * 16 + 2] = RGB15(31, 31, 31);
    if (page == 1) {
        title_line(13, "CHRONO TRIGGER (TM)", true, true);
        title_line(15, "@ 1995 SQUARE CO., LTD.", true, true);
        title_line(17, "LICENSED BY NINTENDO", true, true);
    } else {
        title_line(16, "@ 1995 SQUARE", true, true);
    }
}

void gba_ui_title_menu(bool has_save, u8 cursor)
{
    prepare_title_font();
    gba_ui_clear();
    u32 top = has_save ? 13u : 14u;
    gba_ui_box(5, top, 20, has_save ? 6u : 4u);
    title_line(top + 1u, "> NOUVELLE PARTIE", !has_save || cursor == 0, false);
    if (has_save) { title_line(top + 3u, "> CONTINUER", cursor == 1, false); }
}

void gba_ui_menu(const GbaSaveData *s, u16 place_id, u8 song_id, bool music_paused,
                 u8 place_slot, u8 place_count, u8 cursor, const char *msg)
{
    char buf[16];
    gba_ui_clear();
    gba_ui_box(2, 1, 26, 17);
    gba_ui_put_str(4, 2, "CHRONO TRIGGER GBA");

    gba_ui_put_str(4, 4, "CRONO LV:");
    fmt_u16(buf, s->level);
    gba_ui_put_str(13, 4, buf);
    gba_ui_put_str(17, 4, "XP:");
    fmt_u16(buf, s->xp);
    gba_ui_put_str(20, 4, buf);

    gba_ui_put_str(4, 5, "HP:");
    fmt_u16(buf, s->hp > 0 ? (u32)s->hp : 0u);
    gba_ui_put_str(7, 5, buf);
    gba_ui_put_str(11, 5, "/");
    fmt_u16(buf, (u32)s->hp_max);
    gba_ui_put_str(12, 5, buf);
    gba_ui_put_str(17, 5, "MP:");
    fmt_u16(buf, s->mp > 0 ? (u32)s->mp : 0u);
    gba_ui_put_str(20, 5, buf);

    gba_ui_put_str(4, 6, "G:");
    fmt_u16(buf, s->gold);
    gba_ui_put_str(6, 6, buf);
    gba_ui_put_str(14, 6, "P:");
    fmt_u16(buf, place_id);
    gba_ui_put_str(16, 6, buf);
    gba_ui_put_str(21, 6, "S:");
    fmt_u16(buf, song_id);
    gba_ui_put_str(23, 6, buf);

    gba_ui_put_str(4, 8,  cursor == 0 ? "> COMBAT ATB"  : "  COMBAT ATB");
    gba_ui_put_str(4, 9,  cursor == 1 ? "> SAUVEGARDER" : "  SAUVEGARDER");
    gba_ui_put_str(4, 10, cursor == 2 ? "> CARTE MONDE" : "  CARTE MONDE");
    gba_ui_put_str(4, 11, cursor == 3 ? "> CARTE SUIV." : "  CARTE SUIV.");
    gba_ui_put_str(4, 12, cursor == 4 ? "> MUSIQUE +/-" : "  MUSIQUE +/-");

    gba_ui_put_str(4, 14, "MAP:");
    fmt_u16(buf, (u32)(place_slot + 1u));
    gba_ui_put_str(8, 14, buf);
    gba_ui_put_str(10, 14, "/");
    fmt_u16(buf, place_count);
    gba_ui_put_str(11, 14, buf);
    gba_ui_put_str(16, 14, music_paused ? "AUDIO OFF" : "AUDIO ON ");

    /* Current Chapter 1 objective line. */
    if (!(s->story_flags & STORY_WOKE_BY_MOM)) {
        gba_ui_put_str(4, 15, "BUT: PARLER A MAMAN");
    } else if (!(s->story_flags & STORY_MET_MARLE)) {
        gba_ui_put_str(4, 15, "BUT: FOIRE / MARLE");
    } else if (!(s->story_flags & STORY_MET_LUCCA)) {
        gba_ui_put_str(4, 15, "BUT: TELEPOD / LUCCA");
    } else if (!(s->story_flags & STORY_PORTAL_600)) {
        gba_ui_put_str(4, 15, "BUT: PORTAIL 600 AD");
    } else if (!(s->story_flags & STORY_BOSS_DONE)) {
        gba_ui_put_str(4, 15, "BUT: VAINCRE 600 AD");
    } else {
        gba_ui_put_str(4, 15, "CHAPITRE 1 TERMINE!");
    }

    if (msg != NULL && msg[0] != '\0') {
        gba_ui_put_str(4, 16, msg);
    } else {
        gba_ui_put_str(4, 16, "A:OK  B/R:RETOUR");
    }
}

void gba_ui_battle(const GbaSaveData *s, u8 active_hero, u8 atb_pct, u8 cmd_cursor,
                   s16 e0_hp, s16 e1_hp, const char *status_line)
{
    static const char *const hero_names[3] = { "CRONO", "MARLE", "LUCCA" };
    static const char *const hero_techs[3] = { "CYCLONE 2MP", "SOIN    2MP", "FLAMME  2MP" };
    static const char *const duo_techs[3]  = { "AURA T. 4MP", "EPEE FEU 4M", "GLACE F. 4M" };
    u8 h = active_hero < 3u ? active_hero : 0u;
    char buf[16];
    gba_ui_clear();

    gba_ui_box(1, 0, 28, 3);
    if (status_line != NULL && status_line[0] != '\0') {
        gba_ui_put_str(2, 1, status_line);
    } else {
        gba_ui_put_str(2, 1, "E1:");
        fmt_u16(buf, e0_hp > 0 ? (u32)e0_hp : 0u);
        gba_ui_put_str(5, 1, buf);
        gba_ui_put_str(12, 1, "E2:");
        fmt_u16(buf, e1_hp > 0 ? (u32)e1_hp : 0u);
        gba_ui_put_str(15, 1, buf);
        gba_ui_put_str(21, 1, "ATB:");
        fmt_u16(buf, atb_pct);
        gba_ui_put_str(25, 1, buf);
    }

    gba_ui_box(0, 12, 16, 8);
    gba_ui_put_str(2, 13, cmd_cursor == 0 ? ">ATTAQUER" : " ATTAQUER");
    gba_ui_put_str(1, 14, cmd_cursor == 1 ? ">" : " ");
    gba_ui_put_str(2, 14, hero_techs[h]);
    gba_ui_put_str(1, 15, cmd_cursor == 2 ? ">" : " ");
    gba_ui_put_str(2, 15, duo_techs[h]);
    gba_ui_put_str(2, 16, cmd_cursor == 3 ? ">TONIQUE" : " TONIQUE");
    gba_ui_put_str(11, 16, "X");
    fmt_u16(buf, s->tonics);
    gba_ui_put_str(12, 16, buf);
    gba_ui_put_str(2, 17, cmd_cursor == 4 ? ">FUIR" : " FUIR");
    gba_ui_put_str(2, 18, atb_pct >= 100u ? "PRET!" : "CHARGE...");

    gba_ui_box(16, 12, 14, 8);
    gba_ui_put_str(18, 13, hero_names[h]);
    gba_ui_put_str(18, 14, "LV:");
    fmt_u16(buf, s->level);
    gba_ui_put_str(21, 14, buf);
    gba_ui_put_str(18, 15, "HP:");
    fmt_u16(buf, s->hp > 0 ? (u32)s->hp : 0u);
    gba_ui_put_str(21, 15, buf);
    gba_ui_put_str(18, 16, "MP:");
    fmt_u16(buf, s->mp > 0 ? (u32)s->mp : 0u);
    gba_ui_put_str(21, 16, buf);
    gba_ui_put_str(18, 17, "G:");
    fmt_u16(buf, s->gold);
    gba_ui_put_str(20, 17, buf);
}
