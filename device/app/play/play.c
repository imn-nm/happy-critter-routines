#include "../ui/fx.h"
#include "play.h"
#include "games.h"
#include "classic.h"
#include "../hal.h"
#include "../pet/pet.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"
#include "../ui/swipe.h"
#include "../mytoki.h"
#include "../motion.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define STEP_MS 66
#define SEE_YOU_MS 8000

/* The games menu: every game on one screen, no scrolling (user, 2026-10-25): big circles in three
 * rows of three, each with a picture of the game (device/tools/icons/game-*.svg) and its short name
 * inside. "%s" in a title is the pet's name. Dress up is not a game: it lives in My pet (a long tap
 * on the pet, any time), with choosing the buddy, so it has no circle. */
static const struct { const char *title, *icon; } MENU[GAME_COUNT] = {
    [GAME_DRESSUP] = { "Dress up", "shirt" },
    [GAME_BATH] = { "Bath time", "game-bath" },
    [GAME_CARROT] = { "Carrot catch", "game-carrot" },
    [GAME_BUBBLES] = { "Bubble pop", "game-bubbles" },
};
static const struct { const char *title, *icon; } CLASSIC[CL_COUNT] = {
    [CL_TRAIL] = { "Snack Trail", "game-trail" },
    [CL_MAZE] = { "Maze Munch", "game-maze" },
    [CL_BRICKS] = { "Brick Bounce", "game-bricks" },
    [CL_PAIRS] = { "Pet Pairs", "game-pairs" },
    [CL_DROP] = { "Snack Drop", "game-drop" },
    [CL_ROLL] = { "Roll home", "game-roll" },
};
/* The circles, in reading order, with the short name that fits inside (the game's own screen
 * still says its full name) */
static const struct { bool classic; int id; const char *name; } GAME_CIRCLES[] = {
    { false, GAME_BATH, "Bath" },
    { false, GAME_CARROT, "Carrots" },
    { false, GAME_BUBBLES, "Bubbles" },
    { true, CL_ROLL, "Roll" },   /* short enough for 20 px inside its circle */
    { true, CL_TRAIL, "Trail" },
    { true, CL_MAZE, "Maze" },
    { true, CL_BRICKS, "Bricks" },
    { true, CL_PAIRS, "Pairs" },
    { true, CL_DROP, "Drop" },
};
#define GAME_CIRCLE_COUNT ((int)(sizeof GAME_CIRCLES / sizeof GAME_CIRCLES[0]))
/* Rows of 2, 4 and 3 (user, 2026-10-25) under the clock and the play-time pill (it ends at y 83):
 * 98 px circles 104 apart along a row. The 4 cross the middle of the screen, where it is widest; the
 * 2 sit straight above its inner pair, the 3 tuck in between its circles (90 below). Every circle
 * stays inside the play-time ring at the rim (206 px from the middle at most). */
#define GC_D 98
#define GC_STEP 104
static const struct { int n; int32_t y; } GC_ROWS[] = { { 2, 149 }, { 4, 253 }, { 3, 343 } };

/* Line icons for the dress-up items (the kit draws only Biscuit as pixel art). */
static const char *const ACC_ICON[PET_ACC_COUNT] = {
    [PET_ACC_HAT] = "party", [PET_ACC_STRAW] = "sun", [PET_ACC_CAP] = "cap", [PET_ACC_CROWN] = "crown",
    [PET_ACC_BOW] = "ribbon", [PET_ACC_BEANIE] = "snowflake", [PET_ACC_TIARA] = "sparkles", [PET_ACC_WIZARD] = "wand",
    [PET_ACC_SPECS] = "glasses", [PET_ACC_HEARTS] = "heart", [PET_ACC_SHADES] = "eye",
    [PET_ACC_SCARF] = "wind", [PET_ACC_BOWTIE] = "ribbon", [PET_ACC_MEDAL] = "medal", [PET_ACC_CAPE] = "shield",
};

static stage_t stage;

static struct {
    lv_obj_t *root, *canvas, *shade_top, *shade_low, *bottom, *menu, *menu_pet, *timer;
    lv_obj_t *bar_fill;         /* Bath time: how far the step has got */
    int32_t total;              /* the play time there was at the start, for the timer */
    lv_obj_t *buddy_pet;        /* My pet: the pet trying each choice on */
    bool classic;               /* the game being played is a classic one (classic.c draws it) */
    bool buddy;                 /* My pet is showing */
    bool standalone;            /* opened by a long tap on the pet, not from Playtime */
    int editor_page;            /* My pet: EP_BUDDY .. EP_NECK */
    lv_obj_t *editor;           /* My pet's choices, arrows, dots and note */
    lv_obj_t *card;             /* the younger child's start card: the game's picture to tap */
    int card_game;              /* which circle it starts, or -1 */
    char choice_text[32];       /* what is chosen on the page ("Party hat", "Nothing on") */
    play_character_cb_t on_character;
    header_t head;
    char left_text[32];
    uint16_t *buf;
    led_cache_t cache;          /* what's in buf: a step repaints only what moved */
    lv_timer_t *timer_obj;
    bool in_game, see_you;
    int32_t left;
    float t;
    char next[44], next_icon[20], next_time[8], pet[16];
    play_outfit_cb_t on_outfit;
    int slot;
    /* game controls */
    lv_obj_t *score;
    char sig[160];
} pl;

static void open_menu(void);

/* "%s says" with the pet's name in it */
static void named(char *out, size_t n, const char *fmt)
{
    if (strstr(fmt, "%s")) snprintf(out, n, fmt, pl.pet);
    else snprintf(out, n, "%s", fmt);
}

/* ---------------------------------------------------------------- the stage */
static void to_stage(lv_point_t pt, float *x, float *y)
{
    lv_area_t a;
    lv_obj_get_coords(pl.canvas, &a);
    float P = STAGE_D / 116.0f;
    *x = LW / 2 + (pt.x - a.x1 - STAGE_D / 2.0f) / P;
    *y = LH / 2 + (pt.y - a.y1 - STAGE_D / 2.0f) / P;
}

static void on_stage(lv_event_t *e)
{
    if (!pl.in_game) return;
    lv_event_code_t c = lv_event_get_code(e);
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    float x, y;
    to_stage(pt, &x, &y);
    if (c == LV_EVENT_PRESSED) {
        /* Carrot catch: a tap on the stage starts it (the game shows what to do, no buttons) */
        if (game_current() == GAME_CARROT) { game_ui_t ui; game_ui(&ui); if (ui.state != 1) { carrot_play(); return; } }
        game_press(x, y);
    }
    else if (c == LV_EVENT_PRESSING) game_move(x, y);
    else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) game_release();
}

static void draw_stage(void)
{
    if (pl.in_game) game_draw(&stage);
    else menu_draw(&stage, pl.t);
    led_rect_t px = stage_render(&stage, pl.buf, &pl.cache);
    if (px.x1 > px.x0 && px.y1 > px.y0) {
        lv_area_t at;
        lv_obj_get_coords(pl.canvas, &at);
        lv_area_t changed = { at.x1 + px.x0, at.y1 + px.y0, at.x1 + px.x1 - 1, at.y1 + px.y1 - 1 };
        lv_obj_invalidate_area(pl.canvas, &changed);
    }
}

/* The stage's buffer is going: what the cache remembers of it goes with it. */
static void forget_cache(void)
{
    lv_free(pl.cache.cells);
    memset(&pl.cache, 0, sizeof pl.cache);
}

/* ---------------------------------------------------------------- the header */
static char head_title[40];

/* MyToki 2 Header: the clock, the game's name, the play time left in a mint pill */
static void set_header(const char *icon, const char *title)
{
    (void)icon;
    if (title) snprintf(head_title, sizeof head_title, "%s", title);
    if (!pl.head.root) return;
    /* My pet (Figma "Playtime · My buddy"): the page's name and what is chosen on it (no play time:
     * it isn't a game); the younger child's has no clock */
    bool young = ui_picture();
    pl.head.low = false;
    if (pl.buddy) {   /* the page's name alone: the choices come right under it */
        header_set_sky(&pl.head, NULL);
        header_set_big(&pl.head, false);
        header_set(&pl.head, young ? NULL : ui_clock(), head_title, HEADER_NONE, PILL_CALM, NULL, NULL);
        return;
    }
    /* the younger child's menu: the Sky alone; its start card: the Sky and the game's name, Big (Figma
     * Younger · Playtime · Games, Games · Bath time); in a game, as the older child's */
    if (young && !pl.in_game) {
        /* the menu has no top picture any more (the kite there was hard to read; user, 2026-12-02):
         * the games fill the screen and the ring round them shows the play time. The start card keeps it. */
        header_set_sky(&pl.head, pl.card_game >= 0 ? ui_sky() : NULL);
        header_set_sky_tone(&pl.head, 0);
        header_set_big(&pl.head, pl.card_game >= 0);
        header_set(&pl.head, NULL, pl.card_game >= 0 ? head_title : NULL, HEADER_NONE, PILL_DONE, NULL, NULL);
        return;
    }
    header_set_sky(&pl.head, NULL);
    header_set_big(&pl.head, false);
    /* a classic game (Figma "13 · Classic games"): the clock, its name, the play time left; Maze
     * Munch fills the screen, so no name; Roll home's maze fills the display, so the clock alone (the
     * rim still shows the play time) */
    if (pl.in_game && pl.classic) {
        bool wide = classic_wide(), bare = wide && classic_current() == CL_ROLL;
        header_set(&pl.head, ui_clock(), wide ? NULL : head_title, bare ? HEADER_NONE : HEADER_PILL, PILL_DONE, "kite", pl.left_text);
        return;
    }
    /* the menu and the other games: the clock and the pill only (a title would sit on the games) */
    header_set(&pl.head, ui_clock(), NULL, HEADER_PILL, PILL_DONE, "kite", pl.left_text);
}

/* A 128 px shade at the top and a 152 px one at the bottom so the words read over the room. */
static lv_obj_t *shade(lv_obj_t *parent, int32_t y, int32_t h, bool down)
{
    lv_obj_t *o = ui_box(parent);
    lv_obj_set_size(o, SCREEN_W, h);
    lv_obj_set_pos(o, 0, y);
    static lv_grad_dsc_t g[2];
    lv_grad_dsc_t *gd = &g[down ? 1 : 0];
    gd->dir = LV_GRAD_DIR_VER;
    gd->stops_count = 2;
    gd->stops[0].color = COL(C_INK); gd->stops[0].opa = down ? LV_OPA_TRANSP : 230; gd->stops[0].frac = 0;
    gd->stops[1].color = COL(C_INK); gd->stops[1].opa = down ? 230 : LV_OPA_TRANSP; gd->stops[1].frac = 255;
    lv_obj_set_style_bg_grad(o, gd, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

/* ---------------------------------------------------------------- my pet */
/* My pet (a long tap on the pet, any time; Figma "Playtime · My buddy", 1469:9698, and its Colour, Hat,
 * Face and Neck pages): one pattern for every page. The header names the page and what is chosen on
 * it; under it a row of Choices (72 circles, 16 apart, centred; the chosen one with a lime ring;
 * "Nothing" a dashed empty one); the pet in its room trying the choice on; big arrows at the sides
 * and five dots at the foot turn the pages (so does a swipe); "Press when done" and the cue at the
 * button, which puts it away. A row with more than four choices scrolls sideways. */
enum { EP_BUDDY, EP_COLOUR, EP_HAT, EP_FACE, EP_NECK, EP_COUNT };
static const char *const EP_TITLE[EP_COUNT] = { "My buddy", "Colour", "Hat", "Face", "Neck" };
#define CHOICE_D 72
#define CHOICE_GAP 16
#define CHOICES_Y 98        /* right under the title: at 126 they covered the pet's head, and the hat being chosen (audit, 2026-12-02) */
#define CHOICE_NAME_Y 366   /* what is chosen ("Party hat"), under the pet */

/* the words for what is chosen ("Party hat"; the fur's colour "Cream") */
static const char *const ACC_NAME[PET_ACC_COUNT] = {
    [PET_ACC_HAT] = "Party hat", [PET_ACC_STRAW] = "Sun hat", [PET_ACC_CAP] = "Cap", [PET_ACC_CROWN] = "Crown",
    [PET_ACC_BOW] = "Bow", [PET_ACC_BEANIE] = "Beanie", [PET_ACC_TIARA] = "Tiara", [PET_ACC_WIZARD] = "Wizard hat",
    [PET_ACC_SPECS] = "Glasses", [PET_ACC_HEARTS] = "Heart glasses", [PET_ACC_SHADES] = "Sunglasses",
    [PET_ACC_SCARF] = "Scarf", [PET_ACC_BOWTIE] = "Bow tie", [PET_ACC_MEDAL] = "Medal", [PET_ACC_CAPE] = "Cape",
};
static const char *colour_name(int ch, int col)
{
    static const char *const OWN[PET_CHAR_COUNT] = { "Cream", "Silver", "Orange" };   /* each one's own colour */
    return col == 0 && ch < PET_CHAR_COUNT ? OWN[ch] : pet_chars[ch].colours[col].name;
}

static void editor_page(int page);

static void on_item(lv_event_t *e)
{
    int acc = (int)(intptr_t)lv_event_get_user_data(e), o[3];
    pet_get_outfit(&o[0], &o[1], &o[2]);
    int slot = pl.editor_page - EP_HAT;
    if (acc < 0) {   /* Nothing: take off what this page's slot has on (wearing it again takes it off) */
        if (o[slot] < 0) return;
        acc = o[slot];
    } else if (o[slot] == acc) {
        return;      /* already on */
    }
    if (dressup_wear(acc) && pl.on_outfit) pl.on_outfit();
    if (pl.buddy_pet) pet_react(pl.buddy_pet, PET_CLIP_WAVE);   /* he shows it off */
    pl.sig[0] = 0;   /* the choices again: another is chosen now */
}

static void buddy_changed(int ch, int col)
{
    pet_set_character(ch, col);
    snprintf(pl.pet, sizeof pl.pet, "%s", pet_chars[ch].name);
    if (pl.on_character) pl.on_character();
    if (pl.buddy_pet) pet_react(pl.buddy_pet, PET_CLIP_WAVE);
    pl.sig[0] = 0;
    hal_play(HAL_SOUND_TICK);
}

static void on_buddy_char(lv_event_t *e)
{
    int ch = (int)(intptr_t)lv_event_get_user_data(e), cur, col;
    pet_get_character(&cur, &col);
    if (ch == cur) return;
    buddy_changed(ch, 0);   /* a new character starts in its own colours */
}

static void on_buddy_colour(lv_event_t *e)
{
    int col = (int)(intptr_t)lv_event_get_user_data(e), ch, cur;
    pet_get_character(&ch, &cur);
    if (col == cur) return;
    buddy_changed(ch, col);
}

/* Figma "Choice": a 72 circle; Selected = a 3 px lime ring; Nothing = bg/raised with a dashed line/hill
 * ring and nothing in it; the others bg/chip. */
static lv_obj_t *choice(lv_obj_t *row, bool on, bool nothing, lv_event_cb_t cb, intptr_t arg)
{
    lv_obj_t *b = ui_box(row);
    lv_obj_set_size(b, CHOICE_D, CHOICE_D);
    ui_style_card(b, nothing ? C_RAISED : C_CHIP, LV_RADIUS_CIRCLE, 0, 0);
    if (on) {
        lv_obj_set_style_border_width(b, 3, 0);
        lv_obj_set_style_border_color(b, COL(C_ACTION), 0);
        lv_obj_set_style_border_opa(b, LV_OPA_COVER, 0);
    } else if (nothing) {
        lv_obj_t *d = dotted_outline_create(b, C_HILL_LINE, 999);
        lv_obj_add_flag(d, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_set_size(d, CHOICE_D, CHOICE_D);
    }
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(b, COL(C_HILL_LINE), LV_STATE_PRESSED);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)arg);
    return b;
}

static void on_page_arrow(lv_event_t *e)
{
    int dir = (int)(intptr_t)lv_event_get_user_data(e);
    editor_page((pl.editor_page + dir + EP_COUNT) % EP_COUNT);
    hal_play(HAL_SOUND_TICK);
}

/* The page's choices, the arrows, the dots and the note, built again when a choice changes. */
static void editor_controls(void)
{
    int ch, col, o[3];
    pet_get_character(&ch, &col);
    pet_get_outfit(&o[0], &o[1], &o[2]);
    char sig[48];
    snprintf(sig, sizeof sig, "ep%d|%d,%d|%d,%d,%d", pl.editor_page, ch, col, o[0], o[1], o[2]);
    if (!strcmp(sig, pl.sig) || !pl.editor) return;
    strcpy(pl.sig, sig);
    lv_obj_clean(pl.editor);
    int page = pl.editor_page, n = 0;
    lv_obj_t *row = ui_box(pl.editor);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, CHOICE_GAP, 0);
    lv_obj_t *chosen = NULL;
    if (page == EP_BUDDY) {
        for (int i = 0; i < PET_CHAR_COUNT; i++, n++) {
            lv_obj_t *b = choice(row, i == ch, false, on_buddy_char, i);
            lv_obj_t *face = pet_face_create_round(b, i, i == ch ? col : 0, 56, COL(C_CHIP));
            lv_obj_center(face);
            lv_obj_add_flag(face, LV_OBJ_FLAG_EVENT_BUBBLE);
            if (i == ch) chosen = b;
        }
        snprintf(pl.choice_text, sizeof pl.choice_text, "%s the %s", pet_chars[ch].name, pet_chars[ch].id);
    } else if (page == EP_COLOUR) {
        for (int i = 0; i < PET_COLOUR_COUNT; i++, n++) {
            lv_obj_t *b = choice(row, i == col, false, on_buddy_colour, i);
            lv_obj_t *dot = ui_box(b);
            lv_obj_set_size(dot, 48, 48);
            lv_obj_center(dot);
            ui_style_card(dot, pet_chars[ch].colours[i].swatch, LV_RADIUS_CIRCLE, 0, 0);
            lv_obj_add_flag(dot, LV_OBJ_FLAG_EVENT_BUBBLE);
            if (i == col) chosen = b;
        }
        snprintf(pl.choice_text, sizeof pl.choice_text, "%s", colour_name(ch, col));
    } else {
        int slot = page - EP_HAT, worn = o[slot];
        chosen = choice(row, worn < 0, true, on_item, -1);
        n++;
        for (int a = 0; a < PET_ACC_COUNT; a++) {
            if (pet_acc_slot[a] != slot) continue;
            lv_obj_t *b = choice(row, worn == a, false, on_item, a);
            lv_obj_t *ic = ui_icon(b, ACC_ICON[a], 36, C_TEXT);
            lv_obj_center(ic);
            lv_obj_add_flag(ic, LV_OBJ_FLAG_EVENT_BUBBLE);
            if (worn == a) chosen = b;
            n++;
        }
        snprintf(pl.choice_text, sizeof pl.choice_text, "%s", worn >= 0 ? ACC_NAME[worn] : "Nothing on");
    }
    /* four fit across (336); more scroll sideways, the chosen one in view */
    int32_t w = n * CHOICE_D + (n - 1) * CHOICE_GAP, vw = w < 336 ? w : 336;
    lv_obj_set_size(row, vw, CHOICE_D + 6);
    lv_obj_set_pos(row, CENTER - vw / 2, CHOICES_Y - 3);
    lv_obj_set_style_pad_ver(row, 3, 0);
    if (w > vw) {
        lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(row, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        if (chosen) { lv_obj_update_layout(row); lv_obj_scroll_to_view(chosen, LV_ANIM_OFF); }
    }
    /* the arrows (Figma "Nav button · Big" with the go arrow), round from the last page to the first */
    for (int i = 0; i < 2; i++) {
        lv_obj_t *nb = side_button_create(pl.editor, i == 0, "go");
        side_button_set_big(nb, true, "go");
        lv_obj_t *ic = lv_obj_get_child(nb, 0);
        if (i == 0) { lv_image_set_pivot(ic, 18, 18); lv_image_set_rotation(ic, 1800); }
        lv_obj_add_event_cb(nb, on_page_arrow, LV_EVENT_CLICKED, (void *)(intptr_t)(i == 0 ? -1 : 1));
    }
    /* what is chosen, in words, under him */
    lv_obj_t *nm = ui_label(pl.editor, F_BODY_P, C_TEXT, pl.choice_text);
    lv_obj_set_width(nm, 300);
    lv_obj_set_style_text_align(nm, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(nm, CENTER - 150, CHOICE_NAME_Y);
    /* five dots at y 440: the page's lime and long */
    lv_obj_t *dots = ui_row(pl.editor, 6);
    for (int i = 0; i < EP_COUNT; i++) {
        lv_obj_t *d = ui_box(dots);
        lv_obj_set_size(d, i == page ? 14 : 6, 6);
        ui_style_card(d, i == page ? C_ACTION : C_HILL_LINE, 3, 0, 0);
    }
    lv_obj_update_layout(dots);
    lv_obj_set_pos(dots, CENTER - lv_obj_get_width(dots) / 2, 440);
    /* no "Press when done" and no cue: the Home button puts it away, as it does everything (user, 2026-12-02) */
    set_header(NULL, EP_TITLE[page]);
}

static void buddy_close(void)
{
    if (!pl.buddy) return;
    pl.buddy = false;
    if (pl.buddy_pet) { lv_obj_delete(pl.buddy_pet); pl.buddy_pet = NULL; }
    if (pl.editor) { lv_obj_delete(pl.editor); pl.editor = NULL; }
}

static void editor_page(int page)
{
    pl.editor_page = page;
    pl.sig[0] = 0;
    editor_controls();
    if (pl.editor) fx_spring(lv_obj_get_child(pl.editor, 0), 0);   /* the new page's choices spring in */
}

static void editor_open(int page)
{
    pl.buddy = true;
    pl.in_game = false;
    ui_show(pl.menu, false);
    if (pl.menu_pet) { ui_show(pl.menu_pet, false); pet_set_paused(pl.menu_pet, true); }
    ui_show(pl.canvas, false);
    if (!pl.buddy_pet) {
        pl.buddy_pet = pet_create(pl.root, SCREEN_W);
        lv_obj_set_pos(pl.buddy_pet, 0, 0);
        pet_look_t bl = pet_default_look(SCREEN_W);   /* at Home's height: clear of the choices over him */
        pet_set_look(pl.buddy_pet, &bl);
        lv_obj_move_to_index(pl.buddy_pet, 0);
        pet_set_mood(pl.buddy_pet, PET_MOOD_HAPPY);
        pet_force_clip(pl.buddy_pet, PET_CLIP_WAVE);   /* Figma: he faces the child, waving */
    }
    ui_show(pl.shade_top, true);
    ui_show(pl.shade_low, false);
    ui_show(pl.bottom, false);
    if (!pl.editor) {
        pl.editor = ui_box(pl.root);
        lv_obj_set_size(pl.editor, SCREEN_W, SCREEN_H);
    }
    editor_page(page);
    hal_play(HAL_SOUND_TICK);
}

/* Bath time's steps: soap Scrub, shower Rinse, wind Dry. The one under way has a lime outline, the
 * done ones a mint tick. */
static lv_obj_t *bath_pill(lv_obj_t *parent, const char *icon, const char *text, int state, int32_t x)
{
    lv_obj_t *c = ui_row(parent, 4);
    lv_obj_set_size(c, 98, 44);
    lv_obj_set_pos(c, x, 26);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_style_card(c, C_RAISED, LV_RADIUS_CIRCLE, C_ACTION, state == 1 ? LV_OPA_COVER : 0);
    if (state == 1) lv_obj_set_style_border_width(c, 2, 0);
    uint32_t col = state == 1 ? C_ACTION : state == 2 ? C_DONE : C_TEXT_MUTED;
    ui_icon(c, state == 2 ? "check" : icon, 20, col);
    ui_label(c, F_LABEL, col, text);
    return c;
}

/* Bath time: the three steps, and under them a bar for how far this one has got (it fills as the
 * child scrubs, rinses, dries; the steps are rebuilt only when one is done) */
static void bath_controls(const game_ui_t *ui)
{
    char sig[16];
    snprintf(sig, sizeof sig, "bath%d", ui->step);
    if (strcmp(sig, pl.sig)) {
        strcpy(pl.sig, sig);
        lv_obj_clean(pl.bottom);
        pl.score = NULL;
        static const char *const STEPS[3] = { "Scrub", "Rinse", "Dry" };
        static const char *const ICONS[3] = { "soap", "shower", "wind" };
        for (int i = 0; i < 3; i++) {
            lv_obj_t *c = bath_pill(pl.bottom, ICONS[i], STEPS[i], i == ui->step ? 1 : i < ui->step ? 2 : 0, 80 + i * 104);
            if (i == ui->step) fx_pop(c, 0);
        }
        lv_obj_t *track = ui_box(pl.bottom);
        lv_obj_set_size(track, 200, 12);
        lv_obj_set_pos(track, CENTER - 100, 80);
        ui_style_card(track, C_CHIP, 6, 0, 0);
        pl.bar_fill = ui_box(track);
        lv_obj_set_height(pl.bar_fill, 12);
        ui_style_card(pl.bar_fill, ui->step >= 3 ? C_DONE : C_ACTION, 6, 0, 0);
    }
    if (pl.bar_fill) {
        int32_t w = (int32_t)lroundf(12 + (ui->step >= 3 ? 1 : ui->progress) * 188);
        if (lv_obj_get_width(pl.bar_fill) != w) lv_obj_set_width(pl.bar_fill, w);
    }
}

static void game_controls(void)
{
    game_id_t g = game_current();
    if (g == GAME_DRESSUP) return;   /* dressing up is My pet's now */
    game_ui_t ui;
    game_ui(&ui);
    if (g == GAME_BATH) { bath_controls(&ui); return; }
    char line[48];
    switch (g) {
    case GAME_CARROT: snprintf(line, sizeof line, "%d carrot%s", ui.score, ui.score == 1 ? "" : "s"); break;
    case GAME_BUBBLES:
        if (ui.state == 0) snprintf(line, sizeof line, "Tap to play");
        else if (ui.record) snprintf(line, sizeof line, "New best %d!", ui.score);
        else if (ui.best) snprintf(line, sizeof line, "%d \xC2\xB7 best %d", ui.score, ui.best);
        else snprintf(line, sizeof line, "%d popped", ui.score);
        break;
    default: line[0] = 0; break;
    }
    char sig[160];
    snprintf(sig, sizeof sig, "%d|%s", g, line);
    if (!strcmp(sig, pl.sig)) return;
    strcpy(pl.sig, sig);
    lv_obj_clean(pl.bottom);
    pl.score = NULL;
    pl.bar_fill = NULL;
    /* the score as a Status pill at y 381 */
    pl.score = status_pill_create(pl.bottom, MENU[g].icon, line, C_BONE);
    lv_obj_update_layout(pl.score);
    lv_obj_align(pl.score, LV_ALIGN_TOP_MID, 0, 47);
    fx_pop(pl.score, 0);
}

/* A classic game: its status pill (the count, or what to do) where the game says, or none. */
static void classic_controls(void)
{
    char icon[20], text[48], sig[160];
    bool on = classic_status(icon, sizeof icon, text, sizeof text);
    snprintf(sig, sizeof sig, "cl%d|%d|%s|%s", on, (int)classic_status_y(), icon, text);
    if (!strcmp(sig, pl.sig)) return;
    strcpy(pl.sig, sig);
    lv_obj_clean(pl.bottom);
    pl.score = NULL;
    pl.bar_fill = NULL;
    set_header(NULL, NULL);   /* Maze Munch's name goes once it fills the screen */
    if (!on) return;
    pl.score = status_pill_create(pl.bottom, icon, text, C_BONE);
    lv_obj_update_layout(pl.score);
    lv_obj_align(pl.score, LV_ALIGN_TOP_MID, 0, classic_status_y() - lv_obj_get_y(pl.bottom));
    fx_pop(pl.score, 0);
}

/* ---------------------------------------------------------------- menu and games */
static void game_shown(const char *title)
{
    buddy_close();
    pl.in_game = true;
    pl.sig[0] = 0;
    pl.slot = 0;
    ui_show(pl.menu, false);
    if (pl.menu_pet) { ui_show(pl.menu_pet, false); pet_set_paused(pl.menu_pet, true); }
    ui_show(pl.canvas, !pl.classic);
    ui_show(pl.shade_top, !pl.classic);
    ui_show(pl.shade_low, !pl.classic);
    ui_show(pl.bottom, true);
    set_header(NULL, title);
    hal_play(HAL_SOUND_TICK);
}

static void start_game(int i);
static void on_card(lv_event_t *e) { (void)e; if (pl.card_game >= 0) start_game(pl.card_game); }

/* The younger child's start card (Figma Younger · Games · Bath time): the Sky, the game's name, its
 * picture in a 132 circle with a lime ring to tap, and what comes next on the hill. */
static void show_card(int i)
{
    pl.card_game = i;
    ui_show(pl.menu, false);
    if (!pl.card) {
        pl.card = ui_box(pl.root);
        lv_obj_set_size(pl.card, SCREEN_W, SCREEN_H);
        lv_obj_t *c = ui_box(pl.card);
        lv_obj_set_size(c, 132, 132);
        lv_obj_set_pos(c, CENTER - 66, CENTER - 66);
        ui_style_card(c, C_RAISED, LV_RADIUS_CIRCLE, 0, 0);
        lv_obj_set_style_border_width(c, 4, 0);
        lv_obj_set_style_border_color(c, COL(C_ACTION), 0);
        lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(c, COL(C_CHIP), LV_STATE_PRESSED);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, on_card, LV_EVENT_CLICKED, NULL);
        lv_obj_t *ic = ui_icon(c, "game-bath", 64, C_TEXT);
        lv_obj_center(ic);
        hill_t hl;
        hill_create(pl.card, &hl, NULL);
        if (pl.next[0]) hill_set_next(&hl, pl.next_icon, pl.next, "");
        lv_obj_move_to_index(pl.card, lv_obj_get_index(pl.head.root));   /* under the header */
    }
    lv_obj_t *c = lv_obj_get_child(pl.card, 0);
    const char *icon = GAME_CIRCLES[i].classic ? CLASSIC[GAME_CIRCLES[i].id].icon : MENU[GAME_CIRCLES[i].id].icon;
    ui_icon_px(lv_obj_get_child(c, 0), icon, 64);
    lv_obj_center(lv_obj_get_child(c, 0));
    ui_show(pl.card, true);
    ui_show(pl.timer, false);
    char t[40];
    if (GAME_CIRCLES[i].classic) snprintf(t, sizeof t, "%s", CLASSIC[GAME_CIRCLES[i].id].title);
    else named(t, sizeof t, MENU[GAME_CIRCLES[i].id].title);
    set_header(NULL, t);
    fx_spring(c, 0);
    hal_play(HAL_SOUND_TICK);
}

static void on_game_circle(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (ui_picture()) { show_card(i); return; }
    start_game(i);
}

static void start_game(int i)
{
    pl.card_game = -1;
    if (pl.card) ui_show(pl.card, false);
    ui_show(pl.timer, true);
    if (GAME_CIRCLES[i].classic) {
        classic_id_t g = (classic_id_t)GAME_CIRCLES[i].id;
        pl.classic = true;
        classic_start(g);
        game_shown(CLASSIC[g].title);
        classic_controls();
        return;
    }
    game_id_t g = (game_id_t)GAME_CIRCLES[i].id;
    pl.classic = false;
    game_start(g, pl.pet);
    char t[40];
    named(t, sizeof t, MENU[g].title);
    game_shown(t);
}

/* A game's circle: the raised disc with a hairline rim, the game's picture in lime and, under it
 * inside the circle, its short name in small type (picture view: a bigger picture alone). */
/* The younger child's games (redesigned 2026-12-02; the user: "old school with bad graphics and
 * layout"): four dark discs set like a clover round the wheel's button, each game in its own colour
 * (a thin ring and its picture), its name inside under the picture. Dark ground, colour only in the
 * lines: the old ones were flat blue discs in a square with the names loose between them. */
#define YG_D 146
#define YG_R 121              /* how far each disc's middle is from the middle of the screen */
static const struct { int8_t dx, dy; uint32_t color; } YG[4] = {
    { 0, -1, 0x7CC4FF },      /* Bath: water blue, at the top */
    { 1, 0, 0xF7945A },       /* Carrots: carrot orange, at the right */
    { -1, 0, 0xEAB5DE },      /* Bubbles: soap pink, at the left */
    { 0, 1, 0x65CDAA },       /* Roll home: grass mint, at the bottom */
};
static void game_circle_young(int i)
{
    int32_t cx = CENTER + YG[i].dx * YG_R, cy = CENTER + YG[i].dy * YG_R;
    lv_obj_t *c = ui_box(pl.menu);
    lv_obj_set_size(c, YG_D, YG_D);
    lv_obj_set_pos(c, cx - YG_D / 2, cy - YG_D / 2);
    ui_style_card(c, C_RAISED, LV_RADIUS_CIRCLE, 0, 0);
    lv_obj_set_style_border_width(c, 3, 0);
    lv_obj_set_style_border_color(c, lv_color_mix(lv_color_hex(YG[i].color), COL(C_RAISED), 150), 0);
    lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, COL(C_CHIP), LV_STATE_PRESSED);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, on_game_circle, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    const char *icon = GAME_CIRCLES[i].classic ? CLASSIC[GAME_CIRCLES[i].id].icon : MENU[GAME_CIRCLES[i].id].icon;
    lv_obj_t *ic = ui_icon(c, icon, 64, YG[i].color);
    lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_add_flag(ic, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *l = ui_label(c, &font_pop600_20, C_TEXT, GAME_CIRCLES[i].classic ? CLASSIC[GAME_CIRCLES[i].id].title : GAME_CIRCLES[i].name);
    lv_obj_set_width(l, YG_D - 24);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_add_flag(l, LV_OBJ_FLAG_EVENT_BUBBLE);
}

static void game_circle(int i, bool picture)
{
    int row = 0, k = i;
    while (k >= GC_ROWS[row].n) k -= GC_ROWS[row++].n;
    int32_t cx = SCREEN_W / 2 + (2 * k - (GC_ROWS[row].n - 1)) * GC_STEP / 2, cy = GC_ROWS[row].y;
    lv_obj_t *c = ui_box(pl.menu);
    lv_obj_set_size(c, GC_D, GC_D);
    lv_obj_set_pos(c, cx - GC_D / 2, cy - GC_D / 2);
    ui_style_card(c, C_RAISED, LV_RADIUS_CIRCLE, C_CHIP, LV_OPA_COVER);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_bg_color(c, COL(C_CHIP), LV_STATE_PRESSED);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, on_game_circle, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    const char *icon = GAME_CIRCLES[i].classic ? CLASSIC[GAME_CIRCLES[i].id].icon : MENU[GAME_CIRCLES[i].id].icon;
    lv_obj_t *ic = ui_icon(c, icon, picture ? 52 : 36, C_LIME);
    lv_obj_add_flag(ic, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (picture) { lv_obj_center(ic); return; }
    /* the name at 20, the smallest a child reads (it was 16): the picture a size down and higher,
     * the name across the circle's wide middle */
    lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_t *l = ui_label(c, F_DETAIL, C_TEXT, GAME_CIRCLES[i].name);
    lv_obj_set_width(l, GC_D - 8);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 49);
    lv_obj_add_flag(l, LV_OBJ_FLAG_EVENT_BUBBLE);
}

/* The wheel's round button among the games: back to the wheel. */
static void on_back_to_wheel(lv_event_t *e)
{
    (void)e;
    play_close();
    mytoki_show_wheel();
}

static void open_menu(void)
{
    buddy_close();
    pl.card_game = -1;
    if (pl.card) ui_show(pl.card, false);
    if (pl.timer) ui_show(pl.timer, true);
    classic_stop();
    pl.in_game = false;
    pl.classic = false;
    pl.sig[0] = 0;
    lv_obj_clean(pl.bottom);
    pl.score = NULL;
    pl.bar_fill = NULL;
    ui_show(pl.bottom, false);
    ui_show(pl.menu, true);
    if (pl.menu_pet) { ui_show(pl.menu_pet, true); pet_set_paused(pl.menu_pet, false); pet_react(pl.menu_pet, PET_CLIP_WAVE); }
    ui_show(pl.canvas, false);
    ui_show(pl.shade_top, false);
    ui_show(pl.shade_low, false);
    set_header(NULL, NULL);
    /* the circles spring in, one after another; on the way in from Home they wait for the dip */
    uint32_t wait = pl.timer_obj ? 0 : 150, k = 0, n = lv_obj_get_child_count(pl.menu);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(pl.menu, (int32_t)i);
        if (!lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) fx_spring(c, wait + 30 * k++);
    }
}

static void close_sliding(int dir);

/* The Home button, one step at a time: from a game, a game's start card or My buddy (opened from
 * the games) it is the games again, and only from the games is it Home (user, 2026-12-04: there
 * was no way back to all the games without going Home). False: nothing to step back to here. */
bool play_back(void)
{
    if (!pl.root || pl.see_you || pl.standalone) return false;
    if (!pl.in_game && !pl.buddy && pl.card_game < 0) return false;   /* the games themselves */
    open_menu();
    return true;
}

bool play_in_menu(void) { return pl.root && !pl.in_game && !pl.see_you && !pl.buddy && !pl.standalone; }
bool play_in_game(void) { return pl.root && pl.in_game && !pl.see_you; }

/* Swipe left or right: the menu turns its pages (left for the next games, right to come back), and
 * from the first page a swipe right leaves. A game ignores swipes (a drag is play): only the button
 * (Home) leaves it. Tilting never swipes. */
static bool on_swipe(lv_obj_t *owner, int dir, lv_point_t start, void *user, bool commit)
{
    (void)owner; (void)user;
    if (dir == SWIPE_DOWN) return false;
    if (dir == SWIPE_UP && !pl.in_game && !pl.see_you && !pl.buddy) return false;   /* a flick up isn't a way out */
    if (pl.in_game && !pl.see_you) return false;   /* a game is left only by the button */
    if (!commit) return true;
    if (pl.card_game >= 0 && dir == SWIPE_RIGHT) { open_menu(); return true; }   /* the start card: back to the games */
    /* My pet: left for Dress up, right back to My buddy; right from My buddy leaves it */
    if (pl.buddy && !pl.see_you) {
        if (dir == SWIPE_LEFT) { if (pl.editor_page < EP_COUNT - 1) { editor_page(pl.editor_page + 1); hal_play(HAL_SOUND_TICK); } return true; }
        if (dir == SWIPE_RIGHT && pl.editor_page) { editor_page(pl.editor_page - 1); hal_play(HAL_SOUND_TICK); return true; }
        if (!pl.standalone) { open_menu(); return true; }
        close_sliding(dir);
        return true;
    }
    if (!pl.see_you && dir == SWIPE_LEFT) return true;   /* the games are one list: nothing to the left */
    close_sliding(dir);
    return true;
}

void play_button(void)
{
    if (!pl.root) return;
    /* the check button answers what Playtime asks, and never leaves: the Home button is the way out
     * of a game, the games and My pet (user, 2026-12-02) */
    if (pl.see_you) { play_close(); return; }
    if (pl.standalone || pl.buddy) return;   /* My pet: nothing to check there */
    if (pl.card_game >= 0) { start_game(pl.card_game); return; }   /* the start card: the button plays it */
}

/* ---------------------------------------------------------------- see you later */
static uint32_t seeyou_at;

static void on_ok(lv_event_t *e)
{
    (void)e;
    play_close();
}

/* Figma "Playtime · See you later": a wave, "Play again next free time", "Time to get ready",
 * and what's next in the Next pill. */
static void see_you_later(void)
{
    pl.see_you = true;
    seeyou_at = lv_tick_get();
    lv_obj_clean(pl.root);
    pl.canvas = pl.bottom = pl.menu = pl.menu_pet = pl.shade_top = pl.shade_low = pl.timer = pl.bar_fill = pl.editor = pl.card = NULL;
    pl.card_game = -1;
    pl.buddy_pet = NULL;
    pl.buddy = false;
    pl.head.root = NULL;
    pl.classic = false;
    lv_free(pl.buf);
    pl.buf = NULL;
    forget_cache();
    lv_obj_add_event_cb(pl.root, on_ok, LV_EVENT_CLICKED, NULL);
    /* Figma "Playtime · See you later": the room, Biscuit waving, "Time to get ready", what's next */
    lv_obj_t *pet = pet_create(pl.root, SCREEN_W);
    lv_obj_set_pos(pet, 0, 0);
    pet_look_t sl = pet_default_look(SCREEN_W);   /* at Home's height: the younger child's header reached his ears (audit, 2026-12-02) */
    pet_set_look(pet, &sl);
    pet_force_clip(pet, PET_CLIP_WAVE);
    scrim_create(pl.root);
    hill_t hl;
    hill_create(pl.root, &hl, NULL);
    if (pl.next[0]) hill_set_next(&hl, pl.next_icon, pl.next, ui_picture() ? "" : pl.next_time);
    lime_card_t c;
    lime_card_create(pl.root, &c, 0);
    lime_card_set(&c, "clock", "Time to get ready", CARD_END_NONE);
    lv_obj_update_layout(c.root);
    lv_obj_align(c.root, LV_ALIGN_TOP_MID, 0, 328);   /* under his feet, as Home's notes */
    header_t h;
    header_create(pl.root, &h);
    if (ui_picture()) { header_set_sky(&h, ui_sky()); header_set_big(&h, true); }   /* the younger child's: the Sky, Big */
    header_set(&h, ui_picture() ? NULL : ui_clock(), "See you later!", HEADER_TEXT, PILL_CALM, NULL, "Play again next free time");
    lv_obj_set_style_max_width(h.text, 300, 0);   /* one line: it would break as "free / time" at 272 */
    hal_play(HAL_SOUND_SOON);
    fx_rise(c.root, 14, 120);
    char say[96];
    snprintf(say, sizeof say, "Time to get ready for %s. See you later!", pl.next);
    hal_speak(say);
}

/* ---------------------------------------------------------------- the clock */
static void step(lv_timer_t *t)
{
    (void)t;
    if (pl.see_you) {
        if (lv_tick_get() - seeyou_at >= SEE_YOU_MS) play_close();
        return;
    }
    pl.t += STEP_MS;
    if (pl.buddy) { editor_controls(); return; }
    if (!pl.in_game) return; /* the menu's Biscuit draws himself */
    if (pl.classic) { classic_controls(); return; }   /* it plays on its own timer */
    game_update(STEP_MS);
    game_controls();
    draw_stage();
}

void play_set_paused(bool paused)
{
    if (!pl.root || !pl.timer_obj) return;
    if (paused) lv_timer_pause(pl.timer_obj);
    else lv_timer_resume(pl.timer_obj);
    if (pl.classic) classic_set_paused(paused);
    if (!paused && pl.in_game) motion_level();   /* picked up again: however it's held now is level */
}

void play_set_time_total(int32_t s) { if (pl.root && s > pl.total) { pl.total = s; play_set_time_left(pl.left); } }

void play_set_time_left(int32_t s)
{
    if (!pl.root || pl.see_you || pl.standalone) return;   /* My pet has no play time */
    pl.left = s;
    if (s <= 0) { see_you_later(); return; }
    /* Figma Playtime · Games: "19 min to play" */
    int m = (int)((s + 59) / 60);
    if (m >= 60) snprintf(pl.left_text, sizeof pl.left_text, m % 60 ? "%d hr %d min to play" : "%d hr to play", m / 60, m % 60);
    else snprintf(pl.left_text, sizeof pl.left_text, "%d min to play", m);
    set_header(NULL, NULL);
    /* the rim: what's left of the play time in mint, the whole of it amber under 10 minutes */
    if (s > pl.total) pl.total = s;
    if (pl.timer) {
        if (s < 600) timer_set(pl.timer, TIMER_HURRY, 1000, false);
        else timer_set(pl.timer, TIMER_PLENTY, (int16_t)((int64_t)s * 1000 / (pl.total ? pl.total : 1)), false);
    }
}

bool play_is_open(void) { return pl.root != NULL; }

static void free_buf(lv_event_t *e) { lv_free(lv_event_get_user_data(e)); }

static void forget(void)
{
    if (pl.timer_obj) lv_timer_delete(pl.timer_obj);
    classic_stop();
    if (pl.root && pl.buf) lv_obj_add_event_cb(pl.root, free_buf, LV_EVENT_DELETE, pl.buf);
    else lv_free(pl.buf);
    forget_cache();
    memset(&pl, 0, sizeof pl);
}

void play_close(void)
{
    lv_obj_t *root = pl.root;
    forget();
    /* often called from one of its own buttons: the dip lets LVGL finish the event first */
    if (root) overlay_dip_away(root);
}

static void close_sliding(int dir)
{
    (void)dir;   /* it used to slide off after the finger: a screen-wide slide judders on the board */
    lv_obj_t *root = pl.root;
    forget();
    if (root) overlay_dip_away(root);
}

void play_open(int32_t seconds_left, const char *next_title, const char *next_icon, const char *next_time, const char *pet_name,
               play_outfit_cb_t on_outfit, play_character_cb_t on_character)
{
    if (pl.root) return;
    memset(&pl, 0, sizeof pl);
    pl.on_outfit = on_outfit;
    pl.on_character = on_character;
    snprintf(pl.next, sizeof pl.next, "%s", next_title ? next_title : "");
    snprintf(pl.next_icon, sizeof pl.next_icon, "%s", next_icon ? next_icon : "");
    snprintf(pl.next_time, sizeof pl.next_time, "%s", next_time ? next_time : "");
    snprintf(pl.pet, sizeof pl.pet, "%s", pet_name && *pet_name ? pet_name : "Biscuit");
    pl.root = overlay_create();
    swipe_add(pl.root, on_swipe, NULL);

    /* the stage fills the display (Figma "Scene · full display") */
    pl.buf = lv_malloc(STAGE_D * STAGE_D * 2);
    pl.canvas = lv_canvas_create(pl.root);
    lv_canvas_set_buffer(pl.canvas, pl.buf, STAGE_D, STAGE_D, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(pl.canvas, 0, 0);
    lv_obj_add_flag(pl.canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pl.canvas, on_stage, LV_EVENT_ALL, NULL);
    classic_create(pl.root);   /* the classic games draw here, under the header and the timer */
    pl.shade_top = shade(pl.root, 0, 128, false);
    pl.shade_low = shade(pl.root, 314, 152, true);

    pl.timer = timer_create(pl.root);

    /* the menu: every game on one screen, three rows of three circles; a tap on one plays it, and a
     * swipe right goes back */
    pl.menu = ui_box(pl.root);
    lv_obj_set_size(pl.menu, SCREEN_W, SCREEN_H);
    bool picture = ui_picture();
    pl.card_game = -1;
    if (picture) for (int i = 0; i < 4; i++) game_circle_young(i);   /* Bath, Carrots, Bubbles, Roll home */
    else for (int i = 0; i < GAME_CIRCLE_COUNT; i++) game_circle(i, picture);
    /* the wheel's round button, back among the games now that Biscuit's room has no buttons of its
     * own (user, 2026-12-02): under the older child's rows, in the middle of the younger child's four */
    {
        int32_t d = picture ? 68 : 61;
        lv_obj_t *wb = ui_box(pl.menu);
        lv_obj_set_size(wb, d, d);
        lv_obj_set_pos(wb, CENTER - d / 2, picture ? CENTER - d / 2 : 402);
        ui_style_card(wb, C_RAISED, LV_RADIUS_CIRCLE, 0, 0);
        lv_obj_set_style_border_width(wb, 3, 0);
        lv_obj_set_style_border_color(wb, COL(C_ACTION), 0);
        lv_obj_set_style_border_opa(wb, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(wb, COL(C_CHIP), LV_STATE_PRESSED);
        lv_obj_add_flag(wb, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(wb, 8);
        lv_obj_add_event_cb(wb, on_back_to_wheel, LV_EVENT_CLICKED, NULL);
        lv_obj_center(ui_icon(wb, "wheel", 36, C_ACTION));
    }

    /* the header: the clock, the game's name, the play time left in a mint pill */
    header_create(pl.root, &pl.head);

    pl.bottom = ui_box(pl.root);
    lv_obj_set_size(pl.bottom, SCREEN_W, 132);
    lv_obj_set_pos(pl.bottom, 0, 334);

    open_menu();
    play_set_time_left(seconds_left);
    pl.timer_obj = lv_timer_create(step, STEP_MS, NULL);
    /* opened by a tap on Biscuit or on Games: through black, the games springing up as it lifts (it
     * used to slide in from the right over the wheel; user, 2026-12-02: "the transitions need to be
     * more seamless") */
    overlay_enter_dip(pl.root);
}

/* My pet: a long tap on the pet, any time. The pet in its room, My buddy then Dress up a swipe
 * apart; a swipe right from My buddy (or the button) puts it away. */
void play_open_pet(const char *pet_name, play_outfit_cb_t on_outfit, play_character_cb_t on_character)
{
    if (pl.root) return;
    memset(&pl, 0, sizeof pl);
    pl.standalone = true;
    pl.on_outfit = on_outfit;
    pl.on_character = on_character;
    snprintf(pl.pet, sizeof pl.pet, "%s", pet_name && *pet_name ? pet_name : "Biscuit");
    pl.root = overlay_create();
    swipe_add(pl.root, on_swipe, NULL);
    pl.shade_top = shade(pl.root, 0, 128, false);
    pl.shade_low = shade(pl.root, 314, 152, true);
    header_create(pl.root, &pl.head);
    pl.bottom = ui_box(pl.root);
    lv_obj_set_size(pl.bottom, SCREEN_W, 132);
    lv_obj_set_pos(pl.bottom, 0, 334);
    editor_open(0);
    pl.timer_obj = lv_timer_create(step, STEP_MS, NULL);
    overlay_enter_pop(pl.root);   /* a long tap: it pops up from the middle, over the pet */
}
