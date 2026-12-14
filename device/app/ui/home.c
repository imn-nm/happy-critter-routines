#include "home.h"
#include "fx.h"
#include "wheel.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

/* The worm (Figma "Free time eaten"): coral pixel art, 3.8 px cells. */
static const char *const WORM[] = {
    "................#....#.",
    ".................#..#..",
    ".................####..",
    "................######.",
    ".###..###..###.#####..#",
    "####################..#",
    "#######################",
    "###############.######.",
    ".###..###..###...####..",
    "..#....#....#..........",
};

/* MyToki 2 (Figma "Graphic"): the room fills the 466 screen, or sits in the 298 circle at (84, 84);
 * the younger child's Inset keeps the room's size but shows it in a 438 circle at (14, 14). */
#define FULL_D SCREEN_W
#define SMALL_D 298
#define SMALL_XY 84
#define INSET_D 438
#define INSET_XY 14
#define NOTE_Y 327            /* a note stands under Biscuit's feet, just over the hill (it sat on him at 311 and 319; audit, 2026-12-02) */
#define NOTE_BUTTON_Y 327
/* the younger one step at a time (Figma "Picture row", Kind=Step, Size=Center): a 272 lime circle
 * concentric with the screen, the step's picture (105) and its name (Poppins SemiBold 24) in navy */
#define STEP_D 272
#define STEP_ICON 105
#define STEP_EDGE_D 154       /* the steps before and after, at the sides */
#define STEP_EDGE_ICON 48     /* their picture, in the sliver that shows */
#define STEP_EDGE_FG 0x13192C /* navy at 60 % */
/* the Get ready checklist: rows 59 apart round the centre line */
#define STEPS_Y 100
#define STEPS_H 268
#define STEPS_ROW 90          /* row centres 160, 250, 340: the finished step slips under the pill, not through it (audit, 2026-12-02) */
#define STEPS_FOCUS 250

static struct {
    home_cb_t cb;
    lv_obj_t *page, *pet, *faint, *wheel, *scrim, *timer;
    lv_obj_t *count, *count_left;            /* MID_COUNTDOWN */
    lv_obj_t *step, *step_icon, *step_name;  /* MID_STEP */
    lv_obj_t *step_box;                      /* its ring to tick */
    lv_obj_t *step_edge[2], *step_edge_icon[2], *step_edge_name[2];   /* the step before (left) and after (right) */
    int step_shown, step_back_to;
    char step_sig[64];
    lv_timer_t *step_hold;                   /* the ring ticked: the next step waits a moment */
    struct { char icon[20], text[56]; } step_pend[3];   /* the left, the middle, the right ("": none; the middle: All done!) */
    lv_obj_t *overdue, *overdue_text, *worm;
    lv_obj_t *tap_stars;
    lv_obj_t *left, *right;
    lv_obj_t *bigclock, *charging;
    pill_t bigclock_pill;
    header_t hdr;
    hill_t hill;
    home_bottom_t bottom;
    wheel_list_t steps;
    lv_obj_t *steps_fade;
    lv_obj_t *cue;
    char steps_sig[64];
    uint16_t steps_ticked;
    lime_card_t card;
    bubble_t bubble;
    uint16_t worm_frac;
    float worm_phase;
    lv_obj_t *worm_clip, *worm_ring, *worm_icon;
    char worm_icon_name[20];
    lv_timer_t *worm_timer;
    bool worm_on, worm_off, dark, cue_on, stars_on;   /* the endless animations, run only while they show */
    char title_sig[48];
    home_graphic_t graphic;
    int16_t pet_dim;          /* the look last given to the pet (-1: none yet) */
    uint8_t room_fade;
} h;

static bool pet_held;   /* a long tap on the pet: its release isn't also a tap */
static void fire(lv_event_t *e)
{
    home_event_t ev = (home_event_t)(intptr_t)lv_event_get_user_data(e);
    if (ev == HOME_TAP_PET && pet_held) { pet_held = false; return; }
    if (h.cb) h.cb(ev, 0);
}
static void on_pet_hold(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) pet_held = false;
    else if (c == LV_EVENT_LONG_PRESSED) { pet_held = true; if (h.cb) h.cb(HOME_HOLD_PET, 0); }
}
static void on_wheel(int idx) { if (h.cb) h.cb(HOME_WHEEL_RESULT, idx); }

static void on_hill(hill_tap_t tap)
{
    if (!h.cb) return;
    switch (tap) {
    case HILL_TAP_NEXT: h.cb(HOME_TAP_NEXT, 0); break;
    case HILL_TAP_SPIN: h.cb(HOME_TAP_WHEEL, 0); break;
    case HILL_TAP_PLAY: h.cb(HOME_TAP_PLAY, 0); break;
    case HILL_TAP_BUTTON: h.cb(h.bottom == BOTTOM_GAMES ? HOME_TAP_PLAYTIME : h.bottom == BOTTOM_SPIN ? HOME_TAP_WHEEL : HOME_TAP_CARD, 0); break;
    }
}

/* The worm row: a timer bar. The bar is the time being lost (free time, or the next nice-to-have
 * task), cut into chunks, with what is being eaten in an amber circle at the end. The worm starts as
 * just a head at the start of the bar; its tail stays there, and as time is lost the head moves along
 * at one steady pace and the body grows behind it. So the worm's length is the time used and what is
 * ahead of its head is the time left. Nothing is drawn behind it: what it ate is gone. A smooth wave
 * runs along the body; the head stays level. Older: 5.04 px cells, six chunks, a 284 x 66 row at
 * (91, 219). Younger: 6.52 px cells, two big chunks, a 378 x 86 row at (44, 195). */
#define WORM_COLS 23
#define WORM_HEAD_COL 15      /* the head is the drawing's last 8 columns */
#define WORM_HEAD_W 8
#define WORM_PERIOD_MS 1300
#define WORM_WAVE_UP 1.2f     /* how far the body rises and dips, in cells */
#define WORM_WAVE_LEN 15.0f   /* cells from one crest to the next */
#define WORM_BAND 0xF2787B    /* the darker band between segments */
typedef struct {
    float cell;                 /* a cell of the worm */
    int8_t nchunks;
    int16_t bar_x0, bar_x1;     /* the bar: where the mouth starts, and where the chunks end */
    int16_t chunk_h;
    int16_t ring_d, ring_x;     /* the amber circle at the end */
    int16_t icon_px;
    int16_t row_x, row_y, row_w, row_h;
} worm_geo_t;
static const worm_geo_t WORM_OLD = { 5.04f, 6, 42, 220, 30, 58, 226, 34, 91, 219, 284, 66 };
static const worm_geo_t WORM_YOUNG = { 6.52f, 2, 54, 294, 40, 78, 300, 54, 44, 195, 378, 86 };
static const worm_geo_t *worm_geo = &WORM_OLD;

/* Where the mouth is along the row: one steady pace from the start of the bar to the far side of
 * the circle. */
static float worm_mouth(void)
{
    const worm_geo_t *g = worm_geo;
    return g->bar_x0 + (g->ring_x + g->ring_d - g->bar_x0) * (h.worm_frac / 1000.0f);
}

static void worm_draw(lv_event_t *e)
{
    const worm_geo_t *g = worm_geo;
    lv_obj_t *obj = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    const float ph = h.worm_phase * 6.2831853f, cell = g->cell;
    const float mid = g->row_h / 2.0f;
    const float wx = (float)c.x1, wy = c.y1 + mid - 6.5f * cell;   /* the body's middle on the row's */
    const float mouth = worm_mouth();
    const bool eating = h.worm_frac > 0 && h.worm_frac < 1000;

    /* what is left: the chunks ahead of the mouth (the circle is clipped the same way, in worm_place) */
    const lv_area_t clip = layer->_clip_area;
    int32_t mx = (int32_t)lroundf(wx + mouth);
    if (mx <= clip.x2) {
        if (mx > layer->_clip_area.x1) layer->_clip_area.x1 = mx;
        d.bg_color = COL(C_DONE);
        d.radius = (int32_t)(1.5f * cell);
        const float w = (float)(g->bar_x1 - g->bar_x0) / g->nchunks, gap = 0.35f * cell;
        for (int k = 0; k < g->nchunks; k++) {
            lv_area_t a = { (int32_t)lroundf(wx + g->bar_x0 + k * w + gap), (int32_t)lroundf(c.y1 + mid - g->chunk_h / 2.0f),
                            (int32_t)lroundf(wx + g->bar_x0 + (k + 1) * w - gap) - 1, (int32_t)lroundf(c.y1 + mid + g->chunk_h / 2.0f) - 1 };
            if (ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) lv_draw_rect(layer, &d, &a);
        }
        layer->_clip_area = clip;
    }
    d.radius = 0;

    /* crumbs off the bite: little square cells */
    if (eating) {
        d.bg_color = COL(mouth < g->bar_x1 ? C_DONE : C_STAR);
        for (int i = 0; i < 3; i++) {
            float t = h.worm_phase + i / 3.0f;
            t -= (float)(int)t;
            float x0 = wx + mouth + cell * (0.5f - 4.0f * t - 0.7f * i);
            float y0 = c.y1 + mid - cell * (2.5f + (2.4f + 0.5f * i) * sinf(3.1415927f * t));
            lv_area_t a = { (int32_t)x0, (int32_t)y0, (int32_t)(x0 + cell) - 1, (int32_t)(y0 + cell) - 1 };
            d.bg_opa = (lv_opa_t)(255 * (1.0f - t));
            if (ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) lv_draw_rect(layer, &d, &a);
        }
        d.bg_opa = LV_OPA_COVER;
    }

    /* the body: an even band from the fixed tail to the head, a column at a time, riding the wave.
     * Columns are whole pixels across so they meet cleanly; the wave eases out to nothing where the
     * body meets the head. */
    const float tail = g->bar_x0 - WORM_HEAD_W * cell, head = mouth - WORM_HEAD_W * cell;
    const int cols = (int)ceilf((head - tail) / cell - 0.001f);
    for (int n = 0; n < cols; n++) {
        float top = n == 0 ? 5.5f : n == 1 ? 5.0f : 4.5f, bottom = n == 0 ? 7.5f : n == 1 ? 8.0f : 8.5f;
        float x0 = tail + n * cell, x1 = fminf(x0 + cell, head);
        float ease = fminf(1.0f, (head - x0) / (5.0f * cell));
        float dy = eating ? -WORM_WAVE_UP * cell * sinf(ph - n * (6.2831853f / WORM_WAVE_LEN)) * ease : 0.0f;
        lv_area_t a = { (int32_t)(wx + x0), (int32_t)lroundf(wy + top * cell + dy),
                        (int32_t)(wx + x1) - 1, (int32_t)lroundf(wy + bottom * cell + dy) - 1 };
        if (a.x2 < a.x1) continue;
        d.bg_color = n > 1 && n % 5 == 3 ? lv_color_hex(WORM_BAND) : COL(C_LATE);
        if (ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) lv_draw_rect(layer, &d, &a);
    }
    /* the head, cell for cell, level: it is the bar's leading edge */
    d.bg_color = COL(C_LATE);
    for (int i = WORM_HEAD_COL; i < WORM_COLS; i++) {
        float x0 = wx + head + (i - WORM_HEAD_COL) * cell;
        for (int j = 0; j < 10;) {
            if (WORM[j][i] != '#') { j++; continue; }
            int n = 1;
            while (j + n < 10 && WORM[j + n][i] == '#') n++;
            lv_area_t a = { (int32_t)x0, (int32_t)(wy + j * cell), (int32_t)(x0 + cell) - 1, (int32_t)(wy + (j + n) * cell) - 1 };
            if (ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) lv_draw_rect(layer, &d, &a);
            j += n;
        }
    }
}

/* Every 40 ms while the worm shows: the wave along its body. */
static void worm_tick(lv_timer_t *t)
{
    (void)t;
    if (!h.worm || lv_obj_has_flag(h.overdue, LV_OBJ_FLAG_HIDDEN)) return;
    h.worm_phase += 40.0f / WORM_PERIOD_MS;
    if (h.worm_phase >= 1.0f) h.worm_phase -= 1.0f;
    lv_obj_invalidate(h.worm);
}

/* The circle at the end shows only ahead of the mouth: it sits in a box that starts there. */
static void worm_place(void)
{
    const worm_geo_t *g = worm_geo;
    int32_t x = (int32_t)lroundf(worm_mouth());
    if (x < g->ring_x) x = g->ring_x;
    ui_show(h.worm_clip, x < g->row_w);
    lv_obj_set_pos(h.worm_clip, x, 0);
    lv_obj_set_size(h.worm_clip, g->row_w - x, g->row_h);
    lv_obj_set_pos(h.worm_ring, g->ring_x - x, (g->row_h - g->ring_d) / 2);
}

/* The row and the sentence where the age's Figma has them: older, the sentence (Poppins Medium 24)
 * low at y 368; younger, "Playtime is going away" (Montserrat Bold 32) at 341. */
static void worm_layout(bool young)
{
    const worm_geo_t *g = worm_geo = young ? &WORM_YOUNG : &WORM_OLD;
    lv_obj_set_pos(h.worm, g->row_x, g->row_y);
    lv_obj_set_size(h.worm, g->row_w, g->row_h);
    lv_obj_set_size(h.worm_ring, g->ring_d, g->ring_d);
    ui_icon_px(h.worm_icon, h.worm_icon_name, g->icon_px);
    lv_obj_center(h.worm_icon);
    worm_place();
    const lv_font_t *f = young ? &font_mon700_32 : &font_pop500_24;
    lv_obj_set_style_text_font(h.overdue_text, f, 0);
    lv_obj_set_style_text_line_space(h.overdue_text, young ? 0 : -2, 0);   /* Figma: 40 and 30 px lines */
    lv_obj_set_width(h.overdue_text, young ? 378 : 290);
    lv_obj_align(h.overdue_text, LV_ALIGN_TOP_MID, 0, young ? 341 : 366);
    /* no worm: the sentence has the middle to itself */
    ui_show(h.worm, !h.worm_off);
    if (h.worm_off) lv_obj_align(h.overdue_text, LV_ALIGN_CENTER, 0, young ? -30 : 0);
}

static void ring_opa(void *obj, int32_t v) { lv_obj_set_style_opa(obj, (lv_opa_t)v, 0); }
/* Biscuit can be tapped (free time): pixel sparkles come and go close round him, each in its own
 * time, like a little magic about him (user, 2026-12-02: "magical but not over the top"). A sparkle
 * is drawn in his own pixels (4 px cells): a dot, a small plus, a long plus with a bright middle, and
 * back, drifting up a cell as it goes; then that spot rests. Only the sparkles' own squares are
 * redrawn. */
#define SPARK_CELL 4
#define SPARK_BOX 36          /* a sparkle's square: 9 cells */
#define SPARK_TICK_MS 90
#define SPARK_LIFE 9          /* ticks alight */
static const struct { int16_t x, y; uint8_t period, offset; uint32_t color; } SPARKS[] = {
    { 130, 212, 21, 0, C_TEXT },   { 116, 280, 25, 9, C_ACTION }, { 160, 166, 23, 17, C_BUTTER },
    { 290, 236, 22, 5, C_ACTION }, { 306, 296, 26, 14, C_TEXT },  { 258, 336, 24, 11, C_BUTTER },
    { 172, 342, 27, 20, C_TEXT },  { 284, 176, 25, 3, C_BUTTER },
};
#define NSPARKS (sizeof SPARKS / sizeof SPARKS[0])
static uint32_t spark_t;
static lv_timer_t *spark_timer;

/* how big sparkle i is now: 0 nothing, 1 a dot, 2 a plus, 3 and 4 longer; and how far it has risen */
static int spark_size(unsigned i, int *rise)
{
    uint32_t t = (spark_t + SPARKS[i].offset) % SPARKS[i].period;
    static const uint8_t SIZE[SPARK_LIFE] = { 1, 2, 3, 4, 4, 3, 2, 2, 1 };
    *rise = t < SPARK_LIFE ? (int)(t / 3) : 0;
    return t < SPARK_LIFE ? SIZE[t] : 0;
}

static void spark_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    for (unsigned i = 0; i < NSPARKS; i++) {
        int rise, size = spark_size(i, &rise);
        if (!size) continue;
        int32_t cx = c.x1 + SPARKS[i].x, cy = c.y1 + SPARKS[i].y - rise * SPARK_CELL;
        if (!ui_in_strip(layer, cx - SPARK_BOX, cy - SPARK_BOX, cx + SPARK_BOX, cy + SPARK_BOX)) continue;
        int arm = size - 1;   /* cells each way from the middle */
        d.bg_color = COL(SPARKS[i].color);
        d.bg_opa = size == 1 ? LV_OPA_70 : LV_OPA_COVER;
        for (int k = -arm; k <= arm; k++) {
            lv_area_t hz = { cx + k * SPARK_CELL - 2, cy - 2, cx + k * SPARK_CELL + 1, cy + 1 };
            lv_area_t vt = { cx - 2, cy + k * SPARK_CELL - 2, cx + 1, cy + k * SPARK_CELL + 1 };
            lv_draw_rect(layer, &d, &hz);
            if (k) lv_draw_rect(layer, &d, &vt);
        }
        if (size >= 3) {   /* the bright middle */
            d.bg_color = lv_color_white();
            lv_area_t mid = { cx - 2, cy - 2, cx + 1, cy + 1 };
            lv_draw_rect(layer, &d, &mid);
        }
    }
}

static void spark_tick(lv_timer_t *t)
{
    (void)t;
    if (!h.tap_stars || lv_obj_has_flag(h.tap_stars, LV_OBJ_FLAG_HIDDEN)) return;
    lv_area_t c;
    lv_obj_get_coords(h.tap_stars, &c);
    for (unsigned i = 0; i < NSPARKS; i++) {
        int rise, before = spark_size(i, &rise);
        spark_t++;
        int after = spark_size(i, &rise);
        spark_t--;
        if (!before && !after) continue;
        lv_area_t a = { c.x1 + SPARKS[i].x - SPARK_BOX / 2, c.y1 + SPARKS[i].y - SPARK_BOX, c.x1 + SPARKS[i].x + SPARK_BOX / 2, c.y1 + SPARKS[i].y + SPARK_BOX / 2 };
        lv_obj_invalidate_area(h.tap_stars, &a);
    }
    spark_t++;
}

/* The endless little animations (the cue's breath, the sparkles, the worm) run only while they show
 * and the screen is on: one running keeps LVGL's animation timer, and the chip, awake every frame. */
static void cue_breathe(bool on)
{
    if (on == h.cue_on) return;
    h.cue_on = on;
    lv_anim_delete(h.cue, ring_opa);
    lv_obj_set_style_opa(h.cue, LV_OPA_COVER, 0);
    if (!on) return;
    lv_anim_t ca;
    lv_anim_init(&ca);
    lv_anim_set_var(&ca, h.cue);
    lv_anim_set_exec_cb(&ca, ring_opa);
    lv_anim_set_values(&ca, 255, 110);
    lv_anim_set_duration(&ca, 700);
    lv_anim_set_playback_duration(&ca, 700);
    lv_anim_set_repeat_count(&ca, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&ca);
}

static void stars_run(void)
{
    if (!spark_timer) return;
    if (h.stars_on && !h.dark) lv_timer_resume(spark_timer);
    else lv_timer_pause(spark_timer);
}

static void stars_twinkle(bool on)
{
    if (on == h.stars_on) return;
    h.stars_on = on;
    stars_run();
}

static void worm_run(void)
{
    if (h.worm_on && !h.dark) lv_timer_resume(h.worm_timer);
    else lv_timer_pause(h.worm_timer);
}

void home_pause(bool dark)
{
    h.dark = dark;
    worm_run();
    stars_run();
}

/* Figma Going out · Get ready (Step rows): the step now is a lime row 348 wide, fully round, on the
 * centre line, its words Pill 24; the ones above (done, mint) and below (lime) are 301 wide at 30%,
 * their words Detail 20 (the number and the Checkbox stay their size); further ones fade out. A black
 * fade over the top lets the row above slip under the header. */
static void steps_style(lv_obj_t *card, float d)
{
    float ad = fabsf(d), near = fminf(ad, 1.0f), far = fmaxf(0.0f, ad - 1.0f);
    float size = 1.0f - ui_wheel_rest * (1.0f - near);   /* its size waits for the list to rest */
    int32_t w = (int32_t)lroundf(348 - 47 * size);
    if (lv_obj_get_width(card) != w) {
        lv_obj_set_width(card, w);
        lv_obj_t *l = lv_obj_get_child(card, 1);
        const lv_font_t *f = size < 0.5f ? &font_pop600_24 : F_DETAIL;   /* the words switch half way out */
        if (lv_obj_get_style_text_font(l, 0) != f) {
            lv_obj_set_style_text_font(l, f, 0);
            lv_obj_set_style_max_height(l, 2 * lv_font_get_line_height(f) - 2, 0);   /* two lines at most */
        }
    }
    ui_row_fade(card, (lv_opa_t)(255 * (1.0f - 0.7f * near) * fmaxf(0.0f, 1.0f - far / 0.6f)));   /* the row fades as one, like Figma */
}

/* a tap on any step checks or unchecks it, in any order; sent once the click is over */
static void step_tapped(void *i) { if (h.cb) h.cb(HOME_TAP_STEP, (int)(intptr_t)i); }
static void on_step(lv_event_t *e) { lv_async_call(step_tapped, lv_event_get_user_data(e)); }
/* (-2: all ticked; while a tick is showing, a second tap is a double tap, not the next step) */
static void on_step_one(lv_event_t *e) { (void)e; if (h.step_shown >= 0 && !h.step_hold) lv_async_call(step_tapped, (void *)(intptr_t)h.step_shown); }
/* the step before, at the left: a tap unticks it and it comes back to the middle (ticked by mistake) */
static void on_step_back(lv_event_t *e) { (void)e; if (h.step_back_to >= 0 && !h.step_hold) lv_async_call(step_tapped, (void *)(intptr_t)h.step_back_to); }

/* Figma "Step": 348 wide, 16 / 24 padding, gap 16: the number ("2.", Detail 20 in cream) on a 35 px
 * amber disc, the step (Pill 24, up to two lines of 30), the Checkbox (48). 80 high with one line. */
static void steps_build(const home_view_t *v)
{
    wheel_list_clear(&h.steps);
    for (int i = 0; i < v->steps_total && i < HOME_STEPS_MAX; i++) {
        bool done = v->steps_ticked & (1u << i);
        lv_obj_t *slot = wheel_list_add(&h.steps);
        lv_obj_t *row = ui_row(slot, 16);
        lv_obj_set_width(row, 348);
        lv_obj_set_height(row, LV_SIZE_CONTENT);
        lv_obj_set_style_min_height(row, 80, 0);
        lv_obj_center(row);
        ui_style_card(row, done ? C_DONE : C_ACTION, LV_RADIUS_CIRCLE, 0, 0);
        lv_obj_set_style_pad_ver(row, 16, 0);
        lv_obj_set_style_pad_hor(row, 24, 0);
        lv_obj_set_user_data(row, (void *)(intptr_t)done);
        char num[8];
        snprintf(num, sizeof num, "%d.", i + 1);
        lv_obj_t *disc = ui_box(row);
        lv_obj_set_size(disc, 35, 35);
        ui_style_card(disc, C_HURRY, LV_RADIUS_CIRCLE, 0, 0);
        lv_obj_center(ui_label(disc, F_DETAIL, C_TEXT, num));
        lv_obj_t *l = ui_label(row, &font_pop600_24, C_ON_COLOR, v->step_text[i]);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_line_space(l, -1, 0);                       /* 30 px lines, as Figma's 125% */
        lv_obj_set_style_max_height(l, 2 * lv_font_get_line_height(&font_pop600_24) - 1, 0);   /* two lines at most */
        lv_obj_set_flex_grow(l, 1);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, on_step, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        checkbox_create(row, 48, done);
    }
}

/* The first step not checked yet, from `from` on and round to the top; `from` when all are. */
static int steps_next(uint16_t ticked, int n, int from)
{
    for (int k = 0; k < n; k++) {
        int i = (from + k) % n;
        if (!(ticked & (1u << i))) return i;
    }
    return from;
}

/* The checklist as the view has it. A new list is built on its first step left. A step checked or
 * unchecked changes where it is (lime to mint and the box ticks, or back), then the wheel turns:
 * from a step checked on to the next one left (unless the one on the line is still to do), to a
 * step unchecked. */
static void steps_update(const home_view_t *v)
{
    int n = LV_MIN(v->steps_total, HOME_STEPS_MAX);
    uint16_t ticked = v->steps_ticked & (uint16_t)((1u << n) - 1);
    char sig[64];
    snprintf(sig, sizeof sig, "%d:%.40s", n, v->step_text[0]);
    if (strcmp(sig, h.steps_sig)) {
        snprintf(h.steps_sig, sizeof h.steps_sig, "%s", sig);
        h.steps_ticked = ticked;
        steps_build(v);
        wheel_list_focus(&h.steps, steps_next(ticked, n, 0), false);
        return;
    }
    uint16_t changed = ticked ^ h.steps_ticked;
    if (!changed) return;
    h.steps_ticked = ticked;
    int at = LV_CLAMP(0, wheel_list_current(&h.steps), n - 1), to = at;
    for (int i = 0; i < n; i++) {
        if (!(changed & (1u << i))) continue;
        lv_obj_t *slot = lv_obj_get_child(h.steps.list, i), *row = slot ? lv_obj_get_child(slot, 0) : NULL;
        if (!row) continue;
        bool on = ticked & (1u << i);
        lv_obj_set_user_data(row, (void *)(intptr_t)on);
        card_recolor(row, on ? C_ACTION : C_DONE, on ? C_DONE : C_ACTION, on ? 360 : 240);
        if (on) checkbox_tick(lv_obj_get_child(row, -1));
        else checkbox_untick(lv_obj_get_child(row, -1));
        if (!on) to = i;
        else if (ticked & (1u << at)) to = steps_next(ticked, n, i);
    }
    wheel_list_focus(&h.steps, at, false);   /* where it was, the faded rows restyled */
    if (to != at) wheel_list_turn(&h.steps, to, (changed & ticked) ? 380 : 120);
}

int home_steps_current(void)
{
    if (!h.steps_sig[0] || lv_obj_has_flag(h.steps.list, LV_OBJ_FLAG_HIDDEN)) return -1;
    return wheel_list_current(&h.steps);
}

void home_create(lv_obj_t *page, home_cb_t cb)
{
    memset(&h, 0, sizeof h);
    h.cb = cb;
    h.page = page;
    lv_obj_set_style_bg_color(page, COL(C_SCREEN), 0);

    /* the graphic: Biscuit's room */
    h.pet = pet_create(page, FULL_D);
    lv_obj_set_pos(h.pet, 0, 0);
    lv_obj_add_event_cb(h.pet, fire, LV_EVENT_CLICKED, (void *)(intptr_t)HOME_TAP_PET);
    lv_obj_add_event_cb(h.pet, on_pet_hold, LV_EVENT_ALL, NULL);
    h.graphic = GRAPHIC_FULL;
    h.pet_dim = -1;
    h.faint = faint_circle_create(page);

    /* free time: the activity wheel, the hub at (233, 238) */
    h.wheel = wheel_create(page, on_wheel);
    lv_obj_set_pos(h.wheel, 63, 68);   /* 340 wide, centred at 233, 238 */

    /* running late: the message and the worm eating free time */
    h.overdue = ui_box(page);
    lv_obj_set_size(h.overdue, SCREEN_W, SCREEN_H);
    h.overdue_text = ui_label(h.overdue, F_MESSAGE, C_TEXT, "");
    lv_obj_set_style_text_align(h.overdue_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(h.overdue_text, LV_LABEL_LONG_WRAP);
    h.worm = ui_box(h.overdue);
    lv_obj_add_event_cb(h.worm, worm_draw, LV_EVENT_DRAW_MAIN, NULL);
    /* at the end: what it's eating, in an amber circle, cut off at the worm's mouth */
    h.worm_clip = ui_box(h.worm);
    h.worm_ring = ui_box(h.worm_clip);
    ui_style_card(h.worm_ring, C_STAR, LV_RADIUS_CIRCLE, 0, 0);
    h.worm_icon = ui_icon(h.worm_ring, "kite", 54, C_ON_COLOR);
    snprintf(h.worm_icon_name, sizeof h.worm_icon_name, "kite");
    worm_layout(false);
    h.worm_timer = lv_timer_create(worm_tick, 40, NULL);
    lv_timer_pause(h.worm_timer);   /* until it's running late */

    /* Get ready: the checklist */
    wheel_list_create(page, &h.steps, 0, STEPS_Y, SCREEN_W, STEPS_H, STEPS_FOCUS - STEPS_Y, STEPS_ROW);
    h.steps.style = steps_style;
    /* Figma "Fade" over the top: black down to y 86, clear by 152, so the finished step slips under
     * the header and its pill instead of showing through them */
    h.steps_fade = top_fade_create(page, 86, 152);
    h.graphic = (home_graphic_t)-1;

    /* the steps either side of it, under it (Figma 1471:13333): the one before at the left in mint,
     * the one after at the right in lime, 154 circles at 60 % (drawn as the colours mixed with black,
     * so no layer is needed) with the picture (60) and the name in two lines of Poppins SemiBold 20 */
    static const uint32_t EDGE_BG[2] = { 0x3D7B66, 0x848F43 };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *e = ui_box(page);
        lv_obj_set_size(e, STEP_EDGE_D, STEP_EDGE_D);
        lv_obj_set_pos(e, i ? 298 : 15, CENTER - STEP_EDGE_D / 2);
        ui_style_card(e, EDGE_BG[i], LV_RADIUS_CIRCLE, 0, 0);
        /* the picture alone, in the part of the circle that shows beside the middle one: the name
         * was cut off there ("Take your p"; audit, 2026-12-02) */
        h.step_edge_icon[i] = ui_icon(e, "shirt", STEP_EDGE_ICON, STEP_EDGE_FG);
        ui_icon_px(h.step_edge_icon[i], "shirt", STEP_EDGE_ICON);
        lv_obj_set_pos(h.step_edge_icon[i], i ? STEP_EDGE_D - 17 - STEP_EDGE_ICON : 17, (STEP_EDGE_D - STEP_EDGE_ICON) / 2);
        h.step_edge_name[i] = ui_label(e, &font_pop600_20, STEP_EDGE_FG, "");
        lv_obj_set_size(h.step_edge_name[i], 118, 2 * lv_font_get_line_height(&font_pop600_20));
        lv_obj_set_style_text_align(h.step_edge_name[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(h.step_edge_name[i], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(h.step_edge_name[i], 20, 82);
        ui_show(h.step_edge_name[i], false);
        ui_show(e, false);
        h.step_edge[i] = e;
    }
    /* the one before is the way back: a tap unticks it */
    lv_obj_add_flag(h.step_edge[0], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(h.step_edge[0], COL(C_DONE), LV_STATE_PRESSED);
    lv_obj_add_event_cb(h.step_edge[0], on_step_back, LV_EVENT_CLICKED, NULL);
    h.step_back_to = -1;

    /* the younger child's step: one lime circle in the middle; a tap ticks it, like the button */
    h.step = ui_box(page);
    lv_obj_set_size(h.step, STEP_D, STEP_D);
    lv_obj_set_pos(h.step, CENTER - STEP_D / 2, CENTER - STEP_D / 2);
    ui_style_card(h.step, C_ACTION, LV_RADIUS_CIRCLE, 0, 0);
    lv_obj_set_style_bg_color(h.step, COL(C_TEXT), LV_STATE_PRESSED);
    ui_squish(h.step);
    lv_obj_add_flag(h.step, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(h.step, on_step_one, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_transform_pivot_x(h.step, STEP_D / 2, 0);
    lv_obj_set_style_transform_pivot_y(h.step, STEP_D / 2, 0);
    /* Figma Step, Center (1471:13333): the picture (105) at y 21, the name (Poppins SemiBold 24, one
     * line at y 142, or two smaller ones just above the ring), the Checkbox (Large, 64) at y 188 */
    h.step_icon = ui_icon(h.step, "shirt", STEP_ICON, C_ON_COLOR);
    ui_icon_px(h.step_icon, "shirt", STEP_ICON);
    lv_obj_align(h.step_icon, LV_ALIGN_TOP_MID, 0, 21);
    h.step_name = ui_label(h.step, &font_pop600_24, C_ON_COLOR, "");
    lv_obj_set_width(h.step_name, 236);
    lv_obj_set_style_text_align(h.step_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h.step_name, LV_ALIGN_TOP_MID, 0, 142);
    /* the empty ring: a tap, or the button, ticks it in front of the child before the next step comes */
    h.step_box = checkbox_create(h.step, 64, false);
    lv_obj_align(h.step_box, LV_ALIGN_TOP_MID, 0, 188);
    ui_show(h.step, false);
    h.step_shown = -1;

    /* the last two minutes: "1:46" (Montserrat SemiBold 96, amber) and "left" (Poppins Medium 32) */
    h.count = ui_label(page, &font_mon600_96, C_HURRY, "");
    lv_obj_set_width(h.count, 300);
    lv_obj_set_style_text_align(h.count, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h.count, LV_ALIGN_TOP_MID, 0, 178);
    h.count_left = ui_label(page, &font_pop500_32, C_TEXT_MUTED, "left");
    lv_obj_align(h.count_left, LV_ALIGN_TOP_MID, 0, 261);
    ui_show(h.count, false);
    ui_show(h.count_left, false);

    h.scrim = scrim_create(page);
    h.timer = timer_create(page);
    /* the lime arc at the check button (11 o'clock) while the alarm sounds: a press there says I'm up; it breathes */
    h.cue = cue_create(page);
    cue_set(h.cue, 0, false);

    /* Biscuit can be tapped (free time): pixel sparkles close round him (spark_draw) */
    h.tap_stars = ui_box(page);
    lv_obj_set_size(h.tap_stars, SCREEN_W, SCREEN_H);
    lv_obj_add_event_cb(h.tap_stars, spark_draw, LV_EVENT_DRAW_MAIN, NULL);
    spark_timer = lv_timer_create(spark_tick, SPARK_TICK_MS, NULL);
    lv_timer_pause(spark_timer);

    hill_create(drawer_root() ? drawer_root() : page, &h.hill, on_hill);   /* in the drawer: it stays put while the pages turn */

    /* a note at y 322 (Figma "Note"): a step, a reminder, "2 to finish" */
    lime_card_create(page, &h.card, 0);
    lv_obj_add_flag(h.card.root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(h.card.root, fire, LV_EVENT_CLICKED, (void *)(intptr_t)HOME_TAP_CARD);

    bubble_create(page, &h.bubble);

    h.left = side_button_create(page, true, "star-line");
    lv_obj_add_event_cb(h.left, fire, LV_EVENT_CLICKED, (void *)(intptr_t)HOME_TAP_REWARDS);
    h.right = side_button_create(page, false, "list");   /* the chore list (the house was a mistake; user, 2026-12-02) */
    lv_obj_add_event_cb(h.right, fire, LV_EVENT_CLICKED, (void *)(intptr_t)HOME_TAP_CHORES);

    header_create(page, &h.hdr);
    lv_obj_add_flag(h.hdr.root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(h.hdr.root, fire, LV_EVENT_CLICKED, (void *)(intptr_t)HOME_TAP_SPEAKER);

    /* the night clock on the dock (Figma "Night clock"): Big number 52 at y 30, "Charging · 52%" under
     * it, the alarm's pill low on the screen (y 365) */
    h.bigclock = ui_label(page, F_CLOCK, C_CLOCK, "");
    lv_obj_set_width(h.bigclock, 300);
    lv_obj_set_style_text_align(h.bigclock, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h.bigclock, LV_ALIGN_TOP_MID, 0, 30);
    h.charging = ui_label(page, F_BODY_P, C_TEXT_MUTED, "");
    lv_obj_set_width(h.charging, 300);
    lv_obj_set_style_text_align(h.charging, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h.charging, LV_ALIGN_TOP_MID, 0, 91);
    pill_create(page, &h.bigclock_pill);
}

lv_obj_t *home_pet(void) { return h.pet; }

void home_set_wheel(const char options[][20], int n) { wheel_set_options(h.wheel, options, n); }
void home_wheel_reset(void) { wheel_reset(h.wheel); }

/* The room changed size (full to the small circle, or back): it eases in from a touch smaller. */
static void room_scale(void *obj, int32_t v) { lv_obj_set_style_transform_scale(obj, v, 0); }
static void room_resized(void)
{
    lv_obj_set_style_transform_pivot_x(h.pet, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(h.pet, lv_pct(50), 0);
    lv_anim_delete(h.pet, room_scale);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, h.pet);
    lv_anim_set_exec_cb(&a, room_scale);
    lv_anim_set_values(&a, 230, 256);
    lv_anim_set_duration(&a, 420);
    lv_anim_set_early_apply(&a, true);
    lv_anim_set_path_cb(&a, ui_path_settle);
    lv_anim_start(&a);
}

static bool graphic_room(home_graphic_t g) { return g == GRAPHIC_FULL || g == GRAPHIC_SMALL || g == GRAPHIC_FADED || g == GRAPHIC_INSET; }

static void set_graphic(home_graphic_t g)
{
    bool room = graphic_room(g);
    ui_reveal(h.pet, room, 0);
    ui_reveal(h.faint, g == GRAPHIC_EMPTY, 0);
    ui_reveal(h.scrim, room && g != GRAPHIC_SMALL, 0);
    if (room && g != h.graphic) {
        int32_t d = g == GRAPHIC_SMALL ? SMALL_D : g == GRAPHIC_INSET ? INSET_D : FULL_D;
        int32_t xy = g == GRAPHIC_SMALL ? SMALL_XY : g == GRAPHIC_INSET ? INSET_XY : 0;
        bool small = g == GRAPHIC_SMALL || h.graphic == GRAPHIC_SMALL;
        if (lv_obj_get_width(h.pet) != d) {
            pet_set_size(h.pet, d);
            lv_obj_set_pos(h.pet, xy, xy);
            if (small && h.graphic != (home_graphic_t)-1) room_resized();   /* the room settles into its new size */
        }
    }
    if (room) h.graphic = g;
}

/* a step's picture, the toothbrush on Figma's slant */
static void step_picture_set(lv_obj_t *img, const char *icon, int px)
{
    ui_icon_px(img, icon && *icon ? icon : "check", px);
    lv_image_set_rotation(img, icon && !strcmp(icon, "toothbrush") ? -450 : 0);
}

/* What the three hold: in the middle a step (lime, its picture and name over the empty ring) or "All
 * done!" (mint, a tick, no ring); at the sides the step before and the one after, or nothing.
 * `pop`: the middle springs into place. */
static void step_show_pending(bool pop)
{
    bool all = !h.step_pend[1].text[0];
    lv_obj_set_style_bg_color(h.step, COL(all ? C_DONE : C_ACTION), 0);
    step_picture_set(h.step_icon, all ? "check" : h.step_pend[1].icon, STEP_ICON);
    ui_set_text(h.step_name, all ? "All done!" : h.step_pend[1].text);
    /* one line of 24 at y 142, or two of 20 ending just above the ring */
    int lines = ui_label_fit(h.step_name, &font_pop600_24, F_ITEM, 236, 2);
    int32_t name_h = lines * (lv_font_get_line_height(F_ITEM) + UI_FIT_SPACE) - UI_FIT_SPACE;
    lv_obj_align(h.step_name, LV_ALIGN_TOP_MID, 0, lines > 1 ? 188 - 6 - name_h : 142);
    checkbox_untick(h.step_box);
    ui_show(h.step_box, !all);
    for (int i = 0; i < 2; i++) {
        const char *text = h.step_pend[i ? 2 : 0].text;
        ui_show(h.step_edge[i], text[0] != 0);
        if (!text[0]) continue;
        step_picture_set(h.step_edge_icon[i], h.step_pend[i ? 2 : 0].icon, STEP_EDGE_ICON);
        lv_obj_set_pos(h.step_edge_icon[i], i ? STEP_EDGE_D - 17 - STEP_EDGE_ICON : 17, (STEP_EDGE_D - STEP_EDGE_ICON) / 2);
    }
    if (pop) {
        fx_ripple_from(h.step, STEP_D / 2, STEP_D / 2 + 60, C_DONE);
        fx_pop(h.step, 0);
    }
}

static void step_hold_over(lv_timer_t *t) { (void)t; h.step_hold = NULL; step_show_pending(true); }

/* The younger child's step: the first one not ticked, in the middle, the one before it at the left
 * and the one after at the right. A step ticked (a tap or the button): its ring ticks, and a moment
 * later they all move along (the last: "All done!"). The one at the left tapped: it is unticked and
 * comes straight back to the middle. */
#define STEP_HOLD_MS 650
static void step_one_update(const home_view_t *v)
{
    int n = LV_MIN(v->steps_total, HOME_STEPS_MAX);
    uint16_t ticked = v->steps_ticked & (uint16_t)((1u << n) - 1);
    int at = -1;
    for (int i = 0; i < n; i++) if (!(ticked & (1u << i))) { at = i; break; }
    /* back to the last one ticked before this one (all ticked: the last of them) */
    h.step_back_to = -1;
    for (int i = (at < 0 ? n : at) - 1; i >= 0; i--) if (ticked & (1u << i)) { h.step_back_to = i; break; }
    char sig[64];
    snprintf(sig, sizeof sig, "%d:%.40s", n, v->step_text[0]);
    bool fresh = strcmp(sig, h.step_sig) != 0;
    int was = h.step_shown;
    if (!fresh && at == was) return;
    if (at < 0 && was == -2 && !fresh) return;
    snprintf(h.step_sig, sizeof h.step_sig, "%s", sig);
    h.step_shown = at < 0 ? -2 : at;
    /* the one after: the next not ticked past this one */
    int after = -1;
    for (int i = at + 1; at >= 0 && i < n; i++) if (!(ticked & (1u << i))) { after = i; break; }
    const int slot[3] = { h.step_back_to, at, after };
    for (int k = 0; k < 3; k++) {
        snprintf(h.step_pend[k].icon, sizeof h.step_pend[k].icon, "%s", slot[k] < 0 ? "" : v->step_icon[slot[k]]);
        snprintf(h.step_pend[k].text, sizeof h.step_pend[k].text, "%s", slot[k] < 0 ? "" : v->step_text[slot[k]]);
    }
    if (h.step_hold) { lv_timer_delete(h.step_hold); h.step_hold = NULL; }
    bool forward = !fresh && was >= 0 && (at < 0 || at > was);
    if (forward) {
        /* ticked: the ring ticks on the step that was done, then the next one comes */
        checkbox_tick(h.step_box);
        h.step_hold = lv_timer_create(step_hold_over, STEP_HOLD_MS, NULL);
        lv_timer_set_repeat_count(h.step_hold, 1);
        return;
    }
    step_show_pending(!fresh && was != -1);
}

void home_render(const home_view_t *v)
{
    /* ---- the graphic ---- */
    home_graphic_t g = v->graphic;
    if (v->mid == MID_OVERDUE) g = GRAPHIC_NONE;   /* Figma Task · Running late: no room, no circle */
    else if (v->mid == MID_WHEEL || v->mid == MID_NONE || v->mid == MID_STEPS || v->mid == MID_STEP || v->mid == MID_COUNTDOWN) g = GRAPHIC_NONE;
    set_graphic(g);
    bool pet_on = graphic_room(g);
    pet_set_paused(h.pet, !pet_on);
    if (pet_on) {
        uint8_t fade = g == GRAPHIC_FADED ? 179 : v->room_fade;   /* Faded: the room at 30%, he stays solid */
        if (h.pet_dim != v->pet_dim || h.room_fade != fade) {
            pet_look_t look = pet_default_look(lv_obj_get_width(h.pet));
            look.dim = v->pet_dim;
            look.room_fade = fade;
            pet_set_look(h.pet, &look);
            h.pet_dim = v->pet_dim;
            h.room_fade = fade;
        }
        pet_set_mood(h.pet, v->mood);
        pet_set_activity(h.pet, v->activity);
        pet_force_clip(h.pet, v->force_clip);
        if (v->wake) pet_wake_up(h.pet);
    }
    ui_reveal(h.wheel, v->mid == MID_WHEEL, 16);
    /* room for the wheel: the time left a little higher, the button a little lower */
    /* only when it changes: set again on every tick (four a second) it had the header drawn again each
     * time, and whatever lay over it too: the games, the games' menu (2026-12-08) */
    if (lv_obj_get_style_translate_y(h.hdr.root, 0) != (v->mid == MID_WHEEL ? -22 : 0))
        lv_obj_set_style_translate_y(h.hdr.root, v->mid == MID_WHEEL ? -22 : 0, 0);
    drawer_set_home_dy(v->mid == MID_WHEEL ? 12 : 0);
    wheel_set_pictures(h.wheel, v->picture);
    ui_reveal(h.steps.list, v->mid == MID_STEPS, 16);
    ui_reveal(h.steps_fade, v->mid == MID_STEPS, 0);
    if (v->mid == MID_STEPS) steps_update(v);
    else h.steps_sig[0] = 0;
    ui_reveal(h.step, v->mid == MID_STEP, 0);
    if (v->mid == MID_STEP) step_one_update(v);
    else {
        h.step_sig[0] = 0;
        h.step_shown = h.step_back_to = -1;
        if (h.step_hold) { lv_timer_delete(h.step_hold); h.step_hold = NULL; }
    }
    if (v->mid != MID_STEP) for (int i = 0; i < 2; i++) ui_show(h.step_edge[i], false);
    ui_reveal(h.count, v->mid == MID_COUNTDOWN, 0);
    ui_reveal(h.count_left, v->mid == MID_COUNTDOWN, 0);
    if (v->mid == MID_COUNTDOWN) ui_set_text(h.count, v->countdown);
    bool showing = !lv_obj_has_flag(h.overdue, LV_OBJ_FLAG_HIDDEN);
    if (v->mid != MID_OVERDUE && v->mood == PET_MOOD_SLEEP) ui_hide_now(h.overdue);   /* bedtime: no ghost of the late card */
    else ui_reveal(h.overdue, v->mid == MID_OVERDUE, 12);
    h.worm_on = v->mid == MID_OVERDUE && !v->worm_off;
    h.worm_off = v->worm_off;
    worm_run();
    if (v->mid == MID_OVERDUE) {
        ui_set_text(h.overdue_text, v->overdue_text);
        const char *icon = v->worm_icon[0] ? v->worm_icon : "kite";
        snprintf(h.worm_icon_name, sizeof h.worm_icon_name, "%s", icon);
        if (h.worm_frac != v->worm_frac) { h.worm_frac = v->worm_frac; lv_obj_invalidate(h.worm); }
        worm_layout(v->picture);
        (void)showing;
    }
    ui_show(h.tap_stars, pet_on && v->tap_ring);
    stars_twinkle(pet_on && v->tap_ring);
    /* no lime arc at the button any more (user, 2026-12-02: "remove the arc highlight"): the note
     * itself says to press */
    ui_show(h.cue, false);
    cue_breathe(false);
    if (v->cue) cue_set(h.cue, v->cue_ring, v->cue_dark);

    bool to_sleep = v->mood == PET_MOOD_SLEEP;   /* the night screen: what the day showed goes at once, no ghost of it */
    /* ---- the timer ---- */
    if (!v->timer_show && to_sleep) ui_hide_now(h.timer);
    else ui_reveal(h.timer, v->timer_show, 0);
    if (v->timer_show) timer_set(h.timer, v->timer_tone, v->timer_left, v->timer_pulse);

    /* ---- the header ---- */
    ui_reveal(h.hdr.root, !v->clock, -8);
    if (v->clock) ui_show(h.hdr.foot.root, false);
    ui_reveal(h.bigclock, v->clock, -8);
    ui_reveal(h.bigclock_pill.root, v->clock && v->status[0], -8);
    ui_reveal(h.charging, v->clock && v->note[0], -8);
    if (v->clock) {
        ui_set_text(h.bigclock, v->clock_text);
        ui_set_text(h.charging, v->note);
        pill_set(&h.bigclock_pill, PILL_NIGHT, v->status_icon, v->status);
        lv_obj_update_layout(h.bigclock_pill.root);
        lv_obj_align(h.bigclock_pill.root, LV_ALIGN_TOP_MID, 0, 365 + (38 - lv_obj_get_height(h.bigclock_pill.root)) / 2);
    } else {
        header_below_t below = v->late_chip ? HEADER_PILL
                             : (v->below == BELOW_TIME || v->below == BELOW_STATUS || v->below == BELOW_FREE) ? HEADER_PILL
                             : v->status[0] ? HEADER_TEXT : HEADER_NONE;
        pill_tone_t tone = v->late_chip ? PILL_LATE : v->pill_tone;
        const char *text = v->late_chip ? "Late" : v->status;
        h.hdr.tight = v->mid == MID_WHEEL && v->title[0];   /* free time's wheel: the title at the top, the pill clear of it */
        h.hdr.low = v->mid == MID_STEP;                     /* the younger one-step screens: the title down at y 54 */
        header_set_big(&h.hdr, v->title_big);
        header_set_sky(&h.hdr, v->sky);
        header_set_sky_tone(&h.hdr, v->timer_show ? timer_tone_color(v->timer_tone) : 0);   /* the icon in the timer's colour */
        header_set(&h.hdr, v->clock_line, v->title, below, tone, v->late_chip ? NULL : v->status_icon, text);
        if (strcmp(h.title_sig, v->title)) { snprintf(h.title_sig, sizeof h.title_sig, "%s", v->title); fx_slide(h.hdr.root, 10, 0); }   /* a new screen */
    }

    /* ---- the note ---- */
    bool card = (v->card != CARDPOS_NONE && v->mid != MID_STEPS) || (v->chores_left > 0 && pet_on);
    if (!card && to_sleep) ui_hide_now(h.card.root);
    else ui_reveal(h.card.root, card, 10);
    if (card) {
        lime_card_set_big(&h.card, v->picture);
        if (v->card != CARDPOS_NONE) {
            lime_card_set(&h.card, v->card_icon[0] ? v->card_icon : NULL, v->card_text, v->card_end);
        } else {
            char n[32];
            snprintf(n, sizeof n, "%d chore%s left today", v->chores_left, v->chores_left == 1 ? "" : "s");   /* Figma Going out · At the event */
            lime_card_set(&h.card, "listchecks", n, CARD_END_NONE);
        }
        lv_obj_update_layout(h.card.root);
        lv_obj_align(h.card.root, LV_ALIGN_TOP_MID, 0, (v->mid == MID_OVERDUE && v->picture ? 288   /* between the worm and its sentence, which starts higher for the younger child */
                     : (v->card != CARDPOS_NONE && v->card_end == CARD_END_BUTTON ? NOTE_BUTTON_Y : NOTE_Y) - (v->picture ? 5 : 0)));   /* the younger child's is taller: clear of the hill */
    }

    /* ---- Biscuit's words: beside his head, under whatever the header shows ---- */
    const char *say = v->say[0] ? v->say : v->say_top;
    /* no bubble over him any more (user, 2026-12-08: "remove the speech bubbles on the screen for the
     * pet"); the words still reach here, so it is one line to bring back */
    if (0 && say[0] && pet_on) {
        int32_t below = 128;
        if (!v->clock) {
            lv_obj_update_layout(h.hdr.root);
            below = lv_obj_get_y(h.hdr.root) + lv_obj_get_height(h.hdr.root);
        }
        bubble_set_speaker(&h.bubble, v->picture);   /* the younger child's: said out loud */
        bubble_say_pet(&h.bubble, say, below, v->sides ? (v->picture ? 197 : 206) : SCREEN_H);
    } else bubble_hide(&h.bubble);

    /* ---- the hill ---- */
    h.bottom = v->bottom;
    switch (v->bottom) {
    case BOTTOM_GAMES:   /* the free-time wheel (Figma Free time · Spin): one Games button, no curve; the younger child's is the round game pad */
        /* in Biscuit's room, the wheel beside it: the same two round buttons at either age (the older
         * child's was Next squeezed on one line over a Spin pill; audit, 2026-12-02) */
        if (v->picture || v->spin) hill_set_round(&h.hill, "game", v->spin);
        else hill_set_button(&h.hill, NULL, "Games");
        break;
    case BOTTOM_SPIN:   /* (not used since 2026-12-02) what's next, and back to the wheel */
        if (v->next_title[0]) hill_set_next_button(&h.hill, v->next_icon, v->next_title, v->next_time, "wheel", "Spin");
        else hill_set_button(&h.hill, "wheel", "Spin");
        break;
    case BOTTOM_NEXT: hill_set_next(&h.hill, v->next_icon, v->next_title, v->picture ? "" : v->next_time); break;   /* younger: no times */
    case BOTTOM_NOTE: hill_set_text(&h.hill, v->note); break;
    case BOTTOM_PLAY:
    case BOTTOM_WHEEL: hill_set_switch(&h.hill, v->bottom == BOTTOM_PLAY); break;
    default: hill_set_empty(&h.hill); break;
    }
    hill_set_dots(&h.hill, v->dots ? 1 : -1);

    /* ---- the side buttons (the younger child's are bigger) ---- */
    side_button_set_big(h.left, v->picture, "star-line");
    side_button_set_big(h.right, v->picture, "list");
    ui_reveal(h.left, v->sides, 0);
    ui_reveal(h.right, v->sides && !v->rewards_only, 0);
}

/* The page is `t` screens from the middle of the carousel: the room hangs back a little and the
 * header, the side buttons and the hill lead, so the turn has depth. */
void home_parallax(float t)
{
    int32_t back = (int32_t)lroundf(-t * SCREEN_W * 0.10f), front = (int32_t)lroundf(t * SCREEN_W * 0.08f);
    lv_obj_t *backs[] = { h.pet, h.faint, h.scrim, h.wheel };
    lv_obj_t *fronts[] = { h.hdr.root, h.left, h.right, h.card.root, h.bubble.root, h.bubble.tail };   /* not the hill: the drawer stays put */
    for (size_t i = 0; i < sizeof backs / sizeof *backs; i++) if (lv_obj_get_style_translate_x(backs[i], 0) != back) lv_obj_set_style_translate_x(backs[i], back, 0);
    for (size_t i = 0; i < sizeof fronts / sizeof *fronts; i++) if (lv_obj_get_style_translate_x(fronts[i], 0) != front) lv_obj_set_style_translate_x(fronts[i], front, 0);
}

/* A little joy on the day's wins (the shapes are glow.c's). Done: a breath of light, a mint ring
 * that opens with a cream one after it, twelve rays leaping out, a throw of confetti and a few
 * sparkles; "Done!" springs in, Biscuit's hops throw sparks. The whole day or an event ready:
 * bigger, with three rings, fireworks and confetti drifting down after. Hello (I'm
 * up, welcome home): a hop and sparkles. Nothing shakes: the screen stays still and the joy moves
 * over it. */
void home_celebrate(home_fx_t kind)
{
    if (!h.page) return;
    fx_glow_under(h.page, h.card.root);   /* in the room: under Biscuit's words, the buttons and the header (the hill is in the drawer, over the page) */
    switch (kind) {
    case HOME_FX_DONE:
        fx_glow_bloom(h.page, CENTER, CENTER, 150, C_DONE, 0);
        fx_glow_rays(h.page, CENTER, CENTER, 96, 178, 12, 0, 40);
        fx_glow_shoot(h.page, CENTER, CENTER, 22, 430, 0, 80);
        fx_glow_sparkles(h.page, CENTER, CENTER, 190, 5, C_BUTTER, 1300);
        fx_spring(h.hdr.pill.root, 80);
        break;
    case HOME_FX_BIG:
        fx_glow_bloom(h.page, CENTER, CENTER, 190, C_ACTION, 0);
        fx_glow_rays(h.page, CENTER, CENTER, 96, 196, 24, 0, 40);
        fx_glow_shoot(h.page, CENTER, CENTER, 34, 480, 0, 80);
        fx_glow_firework(h.page, 130, 150, 0, 700);
        fx_glow_firework(h.page, 330, 130, 0, 1100);
        fx_glow_firework(h.page, 233, 110, C_BUTTER, 1500);
        fx_glow_rain(h.page, 0, 1800, 1900);
        fx_glow_sparkles(h.page, CENTER, CENTER, 200, 12, C_BUTTER, 3600);
        fx_spring(h.hdr.pill.root, 80);
        break;
    default:
        fx_glow_sparkles(h.page, CENTER, CENTER, 190, 9, 0, 2400);
        pet_react(h.pet, PET_CLIP_CELEBRATE);
        break;
    }
}
