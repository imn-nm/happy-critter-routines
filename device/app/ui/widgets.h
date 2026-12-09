/*
 * MyToki 2's shared parts (Figma "MyToki 2 · Design system" in section 1052:5356), placed on the
 * 466 x 466 round screen as in Figma: Header, Pill, Timer, Hill (Next / Button / Text / Switch),
 * Page dots, Side nav, Button, Speech, Note, Tab.
 */
#pragma once
#include "lvgl.h"
#include "theme.h"

/* LVGL draws the screen in strips and calls a draw handler once for each; a shape outside the strip
 * being drawn still costs a draw task, so handlers that draw many small shapes skip those (on the
 * board, the timer's dashes alone made 500 tasks a frame). */
static inline bool ui_in_strip(const lv_layer_t *layer, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    const lv_area_t *c = &layer->_clip_area;
    return x1 <= c->x2 && x2 >= c->x1 && y1 <= c->y2 && y2 >= c->y1;
}

/* A wheel's row off the focus line: smaller (256 = full size; `centred`: about its middle) and
 * fainter, the whole row as one piece. Both draw it through a layer; with UI_DEPTH 0 it keeps its
 * size and fades part by part. */
static inline void ui_row_scale(lv_obj_t *row, int32_t scale, bool centred)
{
    if (!UI_DEPTH) scale = 256;
    if (lv_obj_get_style_transform_scale_x(row, 0) == scale) return;
    lv_obj_set_style_transform_scale(row, scale, 0);
    if (centred) {
        lv_obj_set_style_transform_pivot_x(row, LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(row, LV_PCT(50), 0);
    }
}
static inline void ui_row_fade(lv_obj_t *row, lv_opa_t opa)
{
    if (!UI_DEPTH) { if (lv_obj_get_style_opa(row, 0) != opa) lv_obj_set_style_opa(row, opa, 0); }
    else if (lv_obj_get_style_opa_layered(row, 0) != opa) lv_obj_set_style_opa_layered(row, opa, 0);
}

/* ---- MyToki 2 Timer: the dashed arc round the rim, open at the bottom (80 px dashes, 14 px gaps,
 * 9 px wide, round ends, 227 px out). Lit dashes are the time left, from the bottom-left end. ---- */
typedef enum { TIMER_PLENTY, TIMER_HURRY, TIMER_LATE, TIMER_NIGHT } timer_tone_t;
lv_obj_t *timer_create(lv_obj_t *parent);
/* left: 0..1000 of the arc lit. pulse: running over, the lit dashes breathe. */
void timer_set(lv_obj_t *timer, timer_tone_t tone, int16_t left, bool pulse);
/* The colour a tone lights the timer in. */
uint32_t timer_tone_color(timer_tone_t tone);

/* ---- Pill: time left, a status or a count under the title ---- */
typedef enum { PILL_CALM, PILL_HURRY, PILL_LATE, PILL_NIGHT, PILL_STAR, PILL_DONE, PILL_SYSTEM, PILL_ACTION } pill_tone_t;
typedef struct { lv_obj_t *root, *icon, *text; pill_tone_t tone; } pill_t;
void pill_create(lv_obj_t *parent, pill_t *p);
void pill_set(pill_t *p, pill_tone_t tone, const char *icon, const char *text);

/* ---- Header: the clock, the title, then a Pill or a quiet line; 340 wide, centred at y 18 ---- */
typedef enum { HEADER_NONE, HEADER_PILL, HEADER_TEXT } header_below_t;
/* tight: the title right at the top and the pill close under it, clear of free time's wheel.
 * big: Figma Header "Title size=Big" (the screens with no task: night, waking, quiet days, hellos):
 * the title in Montserrat Bold 40, 312 wide, the clock 24 over it, a cream line under it, and its
 * pill down at the foot of the screen (y 385).
 * sky: the younger child's chip over the title instead of the clock (Figma "Sky": the sun by day,
 * the moon at night, or the task's own icon), set with header_set_sky. */
typedef struct { lv_obj_t *root, *clock, *title, *text, *sky, *sky_icon; pill_t pill, foot; bool tight, big, low; char sky_name[20]; uint32_t sky_tone; } header_t;
void header_create(lv_obj_t *parent, header_t *h);
/* clock or title NULL/"" = hidden. */
void header_set(header_t *h, const char *clock, const char *title, header_below_t below,
                pill_tone_t tone, const char *icon, const char *text);
/* Regular (false) or Big (true); takes effect on the next header_set. */
void header_set_big(header_t *h, bool big);
/* The younger child's Sky chip: "sun", "moon" or a task's icon; NULL or "" = none. */
void header_set_sky(header_t *h, const char *icon);
/* The Sky's icon in the timer's colour while a timer runs round the screen; 0 = none runs (the moon
 * iris, anything else amber). */
void header_set_sky_tone(header_t *h, uint32_t color);

/* ---- Hill: the dark curve at the bottom (y 368) with what comes next, one button, a quiet line or
 * the Spin / Play switch, and the carousel's page dots ---- */
typedef enum { HILL_EMPTY, HILL_NEXT, HILL_BUTTON, HILL_TEXT, HILL_SWITCH, HILL_NEXT_BUTTON, HILL_ROUND } hill_kind_t;
typedef struct {
    lv_obj_t *root, *curve, *col;
    lv_obj_t *next, *next_time, *next_icon, *next_task;
    lv_obj_t *line, *line_time, *line_icon, *line_task;   /* Next on one line, over a button */
    lv_obj_t *button, *button_icon, *button_label;
    lv_obj_t *round, *round_icon;   /* the younger child's round picture button (Games: the game pad) */
    lv_obj_t *spin, *spin_icon;     /* and the wheel beside it (taps as Spin) */
    lv_obj_t *text;
    lv_obj_t *sw, *sw_spin, *sw_play;
    lv_obj_t *dots;
    hill_kind_t kind;
    bool styled;                    /* its styles are set for this kind */
    int page;
} hill_t;
/* on_tap fires with HILL_TAP_* as the event's user data cast. */
typedef enum { HILL_TAP_NEXT, HILL_TAP_BUTTON, HILL_TAP_SPIN, HILL_TAP_PLAY } hill_tap_t;
typedef void (*hill_cb_t)(hill_tap_t tap);
void hill_create(lv_obj_t *parent, hill_t *h, hill_cb_t cb);
void hill_set_next(hill_t *h, const char *icon, const char *title, const char *time);
void hill_set_button(hill_t *h, const char *icon, const char *label);
/* The younger child's: a 72 round button with a lime ring and a picture, on the curve (taps as the
 * button); with `spin`, the wheel's round button beside it at the left (taps as Spin). */
void hill_set_round(hill_t *h, const char *icon, bool spin);
/* The curve, what comes next on one line (a tap opens the day), and a small button under it (its
 * icon optional). */
void hill_set_next_button(hill_t *h, const char *icon, const char *title, const char *time, const char *button_icon, const char *label);
void hill_set_text(hill_t *h, const char *text);
void hill_set_switch(hill_t *h, bool play);
void hill_set_empty(hill_t *h);
/* page: -1 = no dots, 0 Rewards, 1 Home, 2 Chores */
void hill_set_dots(hill_t *h, int page);

/* ---- the graphic's frame: the faint empty circle (running late), the top fade under the header ---- */
lv_obj_t *faint_circle_create(lv_obj_t *parent);
lv_obj_t *scrim_create(lv_obj_t *parent);
lv_obj_t *list_fade_create(lv_obj_t *parent, int32_t y);
/* Figma "Fade" over the top of a wheel (Today's schedule, the checklist): 400 wide from x 33, black
 * from the top of the screen down to `black_to`, clear by `clear_by`; the header goes on top of it. */
lv_obj_t *top_fade_create(lv_obj_t *parent, int32_t black_to, int32_t clear_by);

/* ---- the old dot ring: still used by the loading comet, the reward spotlight and the halos ---- */
typedef struct {
    uint8_t count;          /* dots round the whole ring (60) */
    uint8_t lit;            /* dots lit, clockwise from 12 o'clock */
    uint32_t lit_color, dim_color;
    float lit_r, dim_r;
    lv_opa_t lit_opa, dim_opa;
    bool pulse;             /* the ring breathes */
    bool comet;             /* loading: a comet of dots runs round */
    bool confetti;          /* celebrations: lit dots in the kit's colours */
    bool arc;               /* 49 dots on an open arc, the gap at the bottom */
    float edge;             /* a dark rim round every dot; 0 = none */
    uint32_t edge_color;
} ring_style_t;

lv_obj_t *ring_create(lv_obj_t *parent, int32_t radius);
void ring_set(lv_obj_t *ring, const ring_style_t *style);
ring_style_t ring_style(uint8_t lit, uint32_t lit_color, uint32_t dim_color);
/* The clock the headers show ("3:18pm"), kept up to date by the controller. */
void ui_set_clock(int minutes);
const char *ui_clock(void);
/* Picture view (younger kids). Set when the day loads. */
void ui_set_picture(bool picture);
bool ui_picture(void);
/* The younger child's Sky chip for now: the current task's icon, free time's kite, or with nothing
 * on "sun" by day and "moon" at night. Kept up to date by the controller; the overlays and pages
 * read it. */
void ui_set_sky(const char *icon);
const char *ui_sky(void);
void ring_set_scale(lv_obj_t *ring, int32_t permille);
void ring_set_wave(lv_obj_t *ring, bool wave, int8_t drift);

/* ---- the lime arc at the check button (11 o'clock): a press does something now (I'm up, Press to start) ---- */
lv_obj_t *cue_create(lv_obj_t *parent);
/* The screen went dark (true) or came back: the widgets' own timers stop and start. */
void ui_widget_timers_pause(bool paused);
void cue_set(lv_obj_t *cue, uint8_t ring, bool dark);

/* ---- Side nav: Rewards (left) and Chores (right), 54 px at (24, 206) and (388, 206) ---- */
lv_obj_t *side_button_create(lv_obj_t *parent, bool left, const char *icon);
/* The younger child's 72 px buttons (Figma "Side nav · Big"), or back to 54. */
void side_button_set_big(lv_obj_t *b, bool big, const char *icon);

/* ---- the carousel's page dots (0 Rewards, 1 Home, 2 Chores), centred at y 446 ---- */
/* The drawer: the hill at the foot of the three pages, in a layer of its own over the carousel so it
 * stays put while the pages turn (it only rises and sinks). Make it before the pages: hill_create
 * then puts Home's hill in it. drawer_set: where the carousel is, -1 Rewards, 0 Home, 1 Chores. */
lv_obj_t *drawer_create(lv_obj_t *parent, lv_obj_t *home_page);
lv_obj_t *drawer_root(void);
void drawer_set(float t);
void drawer_set_home_dy(int32_t dy);
void drawer_refresh(void);
void page_dots_set(lv_obj_t *dots, int page);

/* ---- Note: lavender, the device telling you something (Plain: an icon; Step: "2/4" and a ring
 * the button ticks). The old "lime card" names stay. ---- */
typedef enum {
    CARD_END_NONE,
    CARD_END_BUTTON,   /* the check button answers it: lime, no ring (the cue at the button says press) */
    CARD_END_TAP,      /* ring: tap it */
    CARD_END_DONE,     /* filled navy circle with a tick */
    CARD_END_OK,       /* lime "OK" pill: closes it */
} card_end_t;

typedef struct {
    lv_obj_t *root, *icon, *steps, *text, *spacer, *end, *end_dot, *end_label;
    card_end_t end_kind;
    int done_shown;
    bool step_look;
    bool big;          /* the younger child's: a 28 px picture, Body 22 */
    int icon_px;
} lime_card_t;
void lime_card_create(lv_obj_t *parent, lime_card_t *c, int32_t width);
void lime_card_set(lime_card_t *c, const char *icon, const char *text, card_end_t end);
/* Step: "done+1/total" in front of the words. */
void lime_card_set_steps(lime_card_t *c, int total, int done);
void lime_card_set_big(lime_card_t *c, bool big);
void lime_card_set_color(lime_card_t *c, uint32_t bg);
void lime_card_wrap(lime_card_t *c, int32_t max_text);

/* ---- Speech: Biscuit's own words, a cream bubble with its tail pointing down-left at him ---- */
typedef struct { lv_obj_t *root, *label, *tail, *speaker; bool top; } bubble_t;
void bubble_create(lv_obj_t *parent, bubble_t *b);
/* x, y: the bubble's top left (kept inside the round screen). */
void bubble_say(bubble_t *b, const char *text, int32_t x, int32_t y);
/* MyToki 2's place for it: beside Biscuit's head, to the right, and under the header; `below` is
 * the lowest y the header reaches (the bubble starts 12 px under it). `avoid_y`: the top of the
 * side buttons when they show (the bubble keeps left of them once it reaches that low), or
 * SCREEN_H when they don't. */
void bubble_say_pet(bubble_t *b, const char *text, int32_t below, int32_t avoid_y);
void bubble_say_top(bubble_t *b, const char *text, int32_t y);
void bubble_hide(bubble_t *b);
/* The younger child's bubbles start with a speaker: a tap on the bubble says its words out loud. */
void bubble_set_speaker(bubble_t *b, bool on);

/* ---- Star pips (Figma "Star pip", "Stars to spend"): the younger child's stars, counted not
 * numbered: up to five filled stars in a row, amber for the ones they have, grey for the ones to
 * earn. `d` the size (36 big, 24 small), `step` from one to the next. ---- */
lv_obj_t *star_pips_create(lv_obj_t *parent, int32_t d, int32_t step);
/* `shown` pips (0..5), the first `lit` of them amber. */
void star_pips_set(lv_obj_t *row, int shown, int lit);

/* ---- the old pill names, on the MyToki 2 Pill (the tone is read from the colour) ---- */
typedef pill_t time_pill_t;
void time_pill_create(lv_obj_t *parent, time_pill_t *p);
void time_pill_set(time_pill_t *p, const char *icon, const char *text, uint32_t tone);
lv_obj_t *status_pill_create(lv_obj_t *parent, const char *icon, const char *text, uint32_t color);

/* ---- Button: Primary (lime), Secondary (lime outline), Tertiary (lime words); 48 / 40 high ---- */
typedef enum { BTN_PRIMARY, BTN_SECONDARY, BTN_TERTIARY } button_kind_t;
lv_obj_t *button_create(lv_obj_t *parent, button_kind_t kind, bool small, const char *icon, const char *label);

/* ---- Tab: a choice in a row; selected = lime outline and lime words ---- */
lv_obj_t *tab_create(lv_obj_t *parent, const char *icon, const char *label);
void tab_select(lv_obj_t *tab, bool selected);
/* A row of tabs on a night pill (Tab bar, Mode switch). */
lv_obj_t *tab_bar_create(lv_obj_t *parent);

/* ---- small things ---- */
lv_obj_t *chip_create(lv_obj_t *parent, uint32_t bg, uint32_t fg, const char *text);
lv_obj_t *dotted_outline_create(lv_obj_t *parent, uint32_t color, int32_t radius);
/* A quiet centred line (260 wide), Detail 20. */
lv_obj_t *note_create(lv_obj_t *parent, int32_t y);

/* Swipe left or right to close: calls `on_close(user)` after the slide. */
void swipe_to_close(lv_obj_t *screen, void (*on_close)(void *user), void *user);
lv_obj_t *overlay_create(void);
void overlay_enter_push(lv_obj_t *overlay);
/* A change of scene through black: the screen under it dims away in 130 ms, the overlay is there, and
 * the black lifts in 190 ms. Nothing slides across the display, so nothing judders on the board, and
 * between two black screens (the wheel and the games) only what is on them changes. */
void overlay_enter_dip(lv_obj_t *overlay);
void overlay_dip_away(lv_obj_t *overlay);
void overlay_enter_rise(lv_obj_t *overlay);
/* Pops up from the middle of the screen: grows from 80 % with a small spring, fading in. */
void overlay_enter_pop(lv_obj_t *overlay);
void overlay_slide_away(lv_obj_t *overlay, int dir);
void overlay_fade_away(lv_obj_t *overlay);

/* ---- a list that turns like a wheel (Today's schedule, Chores, Other things to finish): the row
 * at the focus line is full size; rows above and below shrink and fade the further they are. It
 * scrolls under the finger with momentum and settles a row on the line. ---- */
/* Figma "Checkbox": d 48 (Large) or 24 (Small). Unchecked: a 2 px line/hill ring; Checked: a
 * filled navy circle with a lime tick (28 or 16). */
lv_obj_t *checkbox_create(lv_obj_t *parent, int32_t d, bool checked);
/* An unchecked box ticks itself: the navy fill grows out of the middle, the tick pops in and a
 * mint ripple goes out. The same tick wherever a child finishes something. */
void checkbox_tick(lv_obj_t *box);
/* A button that gives under the finger (to 92 %) and springs back when let go: for the round
 * buttons and pills, not for whole rows. */
void ui_squish(lv_obj_t *obj);
/* A ticked box clears again (a step unchecked): back to the empty ring at once. */
void checkbox_untick(lv_obj_t *box);

/* ---- List rows (Figma "Schedule row" and "Chore row", as the side-by-side screens have them): on
 * the focus line (Center) 416 x 79, fully round, 24 px in: the icon (48), 14 px, the name (Poppins
 * SemiBold 24) over the detail (Detail 20), then a Checkbox (52) or "Now" 16 px from the end. A row
 * away (Edge) is 392 x 74 at 70 %, its icon 44 and Checkbox 48. Done: muted words, ticked. Now: a
 * lime outline, the detail and "Now" in lime. Free time: a mint dashed outline, all mint. Chore:
 * lavender with navy words. The younger child's rows (Figma "Picture row") are bigger pictures and
 * the name alone: Center 400 x 96 with a 72 picture, Edge 328 x 80 with a 38 one at 60 %. ---- */
typedef enum { LROW_DONE, LROW_NOW, LROW_NEXT, LROW_FREE, LROW_CHORE, LROW_CHORE_DONE } lrow_kind_t;
typedef enum { LROW_END_NONE, LROW_END_CHECK, LROW_END_NOW, LROW_END_TICK } lrow_end_t;   /* TICK: the younger child's mint tick on a task done */
/* A row in a wheel slot; `picture`: the younger child's. Sized by list_row_style. */
lv_obj_t *list_row_create(lv_obj_t *slot, lrow_kind_t kind, bool picture, const char *icon, const char *title,
                          const char *detail, lrow_end_t end, bool checked);
/* The younger child's My day: narrower rows (Center 352, Edge 296), so the picture and the name sit
 * nearer the middle, and the names bigger (Poppins SemiBold 28, over two lines when they must; 24
 * when a word wouldn't fit a row away). Right after list_row_create. */
void list_row_set_day(lv_obj_t *card);
/* For wheel_list_t.style: d is how many rows the row is from the line. */
void list_row_style(lv_obj_t *card, float d);
/* For a style: 0 while the wheel being styled moves, 1 at rest. A row's SIZE should follow
 * 1 - ui_wheel_rest * (1 - nearness), so nothing is resized pixel by pixel as the list goes by. */
extern float ui_wheel_rest;
/* The row's Checkbox, or NULL. */
lv_obj_t *list_row_box(lv_obj_t *card);
/* A chore's row ticked where it is: lavender drifts to a night card, the picture and name go quiet,
 * "Done!" in mint, the box ticks. */
void list_row_mark_done(lv_obj_t *card);
/* The younger child's picture for a task or chore: the house means Chores on their screens, so a room
 * to tidy is the sofa and a desk the pencil (Figma Younger · My day). */
const char *picture_icon(const char *icon, const char *title);
#define LROW_GAP 12            /* every list's rows: 12 px apart */
#define LROW_STEP 91           /* Center to Edge: 79 / 2 + 12 + 74 / 2, rounded up; Edge to Edge 86 */
#define LROW_PULL 5            /* rows further out: pulled in this much a row */
#define LROW_PIC_STEP 100      /* younger: 96 / 2 + 12 + 80 / 2 */
#define LROW_PIC_PULL 8        /* 80 + 12 = 92 */

/* ---- motion shared by every move on the Circle ---- */
/* ui_path_out: quick off the mark, a soft landing (a cubic ease-out, snappier than LVGL's).
 * ui_path_settle: lands a touch past the mark and settles back (about 3 %): rows, ticks, pills.
 * ui_path_in_out: a gentle start and a soft landing (quadratic): a whole screen pushed in, which the
 * board draws in only a few frames. */
int32_t ui_path_out(const lv_anim_t *a);
int32_t ui_path_settle(const lv_anim_t *a);
int32_t ui_path_in_out(const lv_anim_t *a);
/* ui_path_spring: a damped spring, two small bounces (pops, things that arrive with weight). */
int32_t ui_path_spring(const lv_anim_t *a);
/* ui_show with motion: coming on, it fades in and rises `dy` px and settles; going off, it fades
 * and sinks, then hides. Safe to call every frame with the same answer. */
void ui_reveal(lv_obj_t *obj, bool show, int32_t dy);
/* Off at once, no fade (the day's card as the night screen comes: its words shouldn't ghost over it). */
void ui_hide_now(lv_obj_t *obj);
/* A card's colour drifts from one colour to another (a chore turning from lavender to done). */
void card_recolor(lv_obj_t *card, uint32_t from, uint32_t to, uint32_t ms);
/* The controller registers how to draw the whole screen again; a page calls ui_render_now() when a
 * change it held back (a row ticked in place) is ready to be laid out. */
void ui_set_render(void (*fn)(void));
void ui_render_now(void);

typedef struct {
    lv_obj_t *list;          /* the scrolling column; add rows with wheel_list_add */
    int32_t focus_y;         /* the focus line, in the list's coordinates */
    int32_t row_h;           /* the slot every row sits in */
    float shrink, fade;      /* per row away from the line (0.16 and 0.30 unless changed) */
    /* when set, it styles each row instead: d is how many rows the row is from the line (signed) */
    void (*style)(lv_obj_t *card, float d);
    int32_t grab_y;          /* where the list was when a finger took it */
    int16_t rest;            /* 0 moving .. 256 at rest: how much of its bigger size the target row has */
    int16_t target;          /* the row the list rests on or is turning to */
} wheel_list_t;
void wheel_list_create(lv_obj_t *parent, wheel_list_t *w, int32_t x, int32_t y, int32_t width, int32_t height,
                       int32_t focus_y, int32_t row_h);
/* An empty slot for a row; put the row's card in it. */
lv_obj_t *wheel_list_add(wheel_list_t *w);
/* Bring row i to the focus line (no animation when anim is false). */
void wheel_list_focus(wheel_list_t *w, int i, bool anim);
/* Move the focus line (focus_y from the list's top); the row on it stays on it. */
void wheel_list_set_focus(wheel_list_t *w, int32_t focus_y);
/* Turn to row i after delay_ms, with the settle. */
void wheel_list_turn(wheel_list_t *w, int i, uint32_t delay_ms);
/* The row on the focus line now. */
int wheel_list_current(const wheel_list_t *w);
void wheel_list_clear(wheel_list_t *w);
/* Rows that move when a list is rebuilt slide from where they were to where they are now, instead
 * of jumping: give each slot a key (its user data, not 0), take the marks before clearing the list,
 * rebuild, then flip. Rows without an old place fade in. */
typedef struct { intptr_t key; int32_t y; } wheel_mark_t;
int wheel_list_mark(wheel_list_t *w, wheel_mark_t *marks, int max);
void wheel_list_flip(wheel_list_t *w, const wheel_mark_t *marks, int n);
