#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "../hal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const uint32_t FX_BRAND[7] = { C_LAVENDER, C_MINT, 0xEAB5DE, C_CORAL, C_SKY, 0xF7945A, C_BUTTER };
const uint32_t FX_PARTY[6] = { C_LAVENDER, C_MINT, 0xEAB5DE, C_CORAL, C_SKY, 0xF7945A };
const uint32_t FX_STARS[4] = { C_BUTTER, 0xEAB5DE, C_LAVENDER, C_SKY };
static uint32_t brand(uint32_t i) { return FX_BRAND[i % 7]; }

#define PI_F 3.14159265f
#define CREAM 0xFFFFF0
#define SALMON 0xF59A76

static float clampf(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease_out(float t) { t = 1 - clampf(t); return 1 - t * t * t; }
static float ease_in(float t) { t = clampf(t); return t * t * t; }
static float ease_in_out(float t) { t = clampf(t); return t < .5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2; }
static float ease_out_back(float t, float s) { t = clampf(t) - 1; return t * t * ((s + 1) * t + s) + 1; }
static lv_color_t mix(uint32_t a, uint32_t b, float t)
{
    t = clampf(t);
    int r = (int)(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t);
    int g = (int)(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t);
    int bl = (int)((a & 255) * (1 - t) + (b & 255) * t);
    return lv_color_make((uint8_t)r, (uint8_t)g, (uint8_t)bl);
}

/* A free-floating object: not laid out by a flex parent, not tappable. */
static lv_obj_t *loose(lv_obj_t *parent)
{
    lv_obj_t *o = ui_box(parent);
    lv_obj_add_flag(o, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void free_user_data(lv_event_t *e) { lv_free(lv_obj_get_user_data(lv_event_get_target(e))); }
static void delete_var(lv_anim_t *a) { lv_obj_delete(a->var); }
static void free_anim_data(lv_anim_t *a) { lv_free(a->user_data); }

static int32_t anim_arg(void *var, lv_anim_exec_xcb_t cb)
{
    lv_anim_t *a = lv_anim_get(var, cb);
    return a ? (int32_t)(intptr_t)a->user_data : 0;
}

static void start_anim(lv_obj_t *o, lv_anim_exec_xcb_t exec, void *user, int32_t v0, int32_t v1, uint32_t ms, uint32_t delay,
                       lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_user_data(&a, user);
    lv_anim_set_values(&a, v0, v1);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    lv_anim_set_early_apply(&a, false);
    lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void start_1000(lv_obj_t *o, lv_anim_exec_xcb_t exec, int32_t arg, uint32_t ms, uint32_t delay,
                       lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_delete(o, exec);
    start_anim(o, exec, (void *)(intptr_t)arg, 0, 1000, ms, delay, path, done);
}

/* ================================================================ timeline */
typedef struct { fx_cb_t fn; void *user; lv_obj_t *owner; lv_timer_t *timer; } at_t;

static void at_gone(lv_event_t *e)
{
    at_t *a = lv_event_get_user_data(e);
    lv_timer_delete(a->timer);
    lv_free(a);
}

static void at_fire(lv_timer_t *t)
{
    at_t *a = lv_timer_get_user_data(t);
    lv_obj_remove_event_cb_with_user_data(a->owner, at_gone, a);
    fx_cb_t fn = a->fn;
    void *user = a->user;
    lv_obj_t *owner = a->owner;
    lv_free(a);
    lv_timer_delete(t);
    fn(owner, user);
}

void fx_at(lv_obj_t *owner, uint32_t ms, fx_cb_t fn, void *user)
{
    if (!owner || !fn) return;
    at_t *a = lv_malloc(sizeof(at_t));
    a->fn = fn;
    a->user = user;
    a->owner = owner;
    a->timer = lv_timer_create(at_fire, ms ? ms : 1, a);
    lv_timer_set_repeat_count(a->timer, 1);
    lv_timer_set_auto_delete(a->timer, false);
    lv_obj_add_event_cb(owner, at_gone, LV_EVENT_DELETE, a);
}

/* ================================================================ confetti */
/* The pieces are the spark layer's (glow.c): smooth dots and paper strips, one draw for all of
 * them. (Each used to be an object of its own, a square-cornered box.) */
void fx_confetti(lv_obj_t *parent, int32_t cx, int32_t cy, int n, const uint32_t *colors, int ncolors, int32_t spread)
{
    (void)colors; (void)ncolors;
    fx_glow_shoot(parent, cx, cy, n, spread * 2, 0, 0);
}

void fx_sparks(lv_obj_t *parent, int32_t x, int32_t y, int side)
{
    fx_glow_spray(parent, x, y, 4, side < 0 ? -145 : -35, 20, 210, 0);
}

void fx_drizzle(lv_obj_t *parent, uint32_t ms, const uint32_t *colors, int ncolors)
{
    (void)colors; (void)ncolors;
    fx_glow_rain(parent, 0, ms, 0);
}

/* ================================================================ the burst */
/* The charge is drawn here (24 dots light up round the centre, then squeeze in). The burst itself
 * is the spark layer's: a bloom of light, rings that open one after another, rays. (It used to be
 * four see-through discs, rings of 128 little dots and 16 hairlines, every frame.) */
typedef struct { int32_t cx, cy, t; fx_burst_cfg_t cfg; } burst_t;

static void disc(lv_layer_t *layer, float x, float y, float r, lv_color_t c, lv_opa_t opa)
{
    if (opa <= LV_OPA_MIN || r <= 0.4f) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = opa;
    d.radius = LV_RADIUS_CIRCLE;
    int32_t dia = (int32_t)lroundf(r * 2);
    if (dia < 2) dia = 2;
    lv_area_t a = { (int32_t)lroundf(x - dia / 2.0f), (int32_t)lroundf(y - dia / 2.0f), 0, 0 };
    a.x2 = a.x1 + dia - 1;
    a.y2 = a.y1 + dia - 1;
    if (ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) lv_draw_rect(layer, &d, &a);
}

static void burst_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    burst_t *b = lv_obj_get_user_data(obj);
    if (!b) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    float cx = c.x1 + b->cx, cy = c.y1 + b->cy;
    float t = b->t / 1000.0f, at = b->cfg.burst_at / 1000.0f;
    float wind = ease_in((t - (at - 0.15f)) / 0.15f), r = 56 - 8 * wind;
    for (int i = 0; i < 24; i++) {
        float a = -PI_F / 2 + i * PI_F / 12, x = cx + r * cosf(a), y = cy + r * sinf(a);
        float lit_at = at * (0.17f + i * 0.026f);
        bool lit = t >= lit_at;
        float pop = lit ? 1 + 0.6f * expf(-(t - lit_at) * 22) : 0;
        lv_opa_t opa = lit ? LV_OPA_COVER : (lv_opa_t)(255 * 0.9f * clampf((t - 0.03f) / 0.2f));
        disc(layer, x, y, lit ? 2.8f * pop : 1.5f, lit ? mix(brand((uint32_t)i), CREAM, wind) : COL(C_LINE), opa);
    }
}

static void burst_step(void *var, int32_t v)
{
    lv_obj_t *obj = var;
    burst_t *b = lv_obj_get_user_data(obj);
    if (!b) return;
    b->t = v;
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    lv_area_t a = { c.x1 + b->cx - 72, c.y1 + b->cy - 72, c.x1 + b->cx + 72, c.y1 + b->cy + 72 };
    lv_obj_invalidate_area(obj, &a);
}

lv_obj_t *fx_burst_create(lv_obj_t *parent, int32_t cx, int32_t cy, const fx_burst_cfg_t *cfg)
{
    if (!parent || !cfg) return NULL;
    uint32_t at = cfg->burst_at;
    int32_t r0 = cfg->wave_r0 ? cfg->wave_r0 : 44, span = cfg->wave_span ? cfg->wave_span : 190;
    static const uint32_t WAVE[3] = { C_ACTION, CREAM, C_SYSTEM };
    if (cfg->flash_r > 0) fx_glow_bloom(parent, cx, cy, cfg->flash_r * 2 / 3, C_ACTION, at);
    for (int w = 0; w < cfg->waves && w < 3; w++)
        fx_glow_ring(parent, cx, cy, r0 + 14 * w, r0 + span - 26 * w, WAVE[w], 620 + 60 * (uint32_t)w, at + 110 * (uint32_t)w);
    if (cfg->rays) fx_glow_rays(parent, cx, cy, r0 + 40, r0 + 130, 24, 0, at + 30);
    if (!cfg->charge || !at) return NULL;
    lv_obj_t *o = loose(parent);
    lv_obj_set_pos(o, 0, 0);
    int32_t w = lv_obj_get_width(parent), h = lv_obj_get_height(parent);   /* a brand-new overlay has no size yet */
    lv_obj_set_size(o, w > 0 ? w : SCREEN_W, h > 0 ? h : SCREEN_H);
    burst_t *b = lv_malloc_zeroed(sizeof(burst_t));
    b->cx = cx;
    b->cy = cy;
    b->cfg = *cfg;
    lv_obj_set_user_data(o, b);
    lv_obj_add_event_cb(o, free_user_data, LV_EVENT_DELETE, NULL);
    lv_obj_add_event_cb(o, burst_draw, LV_EVENT_DRAW_MAIN, NULL);
    start_anim(o, burst_step, NULL, 0, (int32_t)at, at, 0, lv_anim_path_linear, delete_var);
    return o;
}

/* ================================================================ entrances */
static void rise_exec(void *var, int32_t t)
{
    int32_t dy = anim_arg(var, rise_exec);
    int32_t tt = t > 1000 ? 1000 : t;
    lv_obj_set_style_opa(var, (lv_opa_t)(255 * tt / 1000), 0);
    lv_obj_set_style_translate_y(var, dy * (1000 - t) / 1000, 0);
}

static void rise_done(lv_anim_t *a)
{
    lv_obj_set_style_opa(a->var, LV_OPA_COVER, 0);
    lv_obj_set_style_translate_y(a->var, 0, 0);
}

void fx_rise(lv_obj_t *o, int32_t dy, uint32_t delay)
{
    if (!o) return;
    lv_obj_set_style_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_translate_y(o, dy, 0);
    start_1000(o, rise_exec, dy, 420, delay, ui_path_settle, rise_done);
}

void fx_rise_children(lv_obj_t *parent, int32_t dy, uint32_t stagger)
{
    if (!parent) return;
    uint32_t n = lv_obj_get_child_count(parent), k = 0;
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(parent, (int32_t)i);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
        fx_rise(c, dy, stagger * k++);
    }
}

static void slide_exec(void *var, int32_t t)
{
    int32_t dy = anim_arg(var, slide_exec);
    lv_obj_set_style_translate_y(var, dy * (1000 - t) / 1000, 0);
}

static void slide_done(lv_anim_t *a) { lv_obj_set_style_translate_y(a->var, 0, 0); }

void fx_slide(lv_obj_t *o, int32_t dy, uint32_t delay)
{
    if (!o) return;
    lv_obj_set_style_translate_y(o, dy, 0);
    start_1000(o, slide_exec, dy, 380, delay, ui_path_settle, slide_done);
}

/* a spring: 1 - amp * e^(-8 tau) cos(15 tau), like the mock's title words */
static void spring_exec(void *var, int32_t ms)
{
    int32_t amp = anim_arg(var, spring_exec);   /* in hundredths */
    float tau = ms / 1000.0f;
    float s = 1 - amp / 100.0f * expf(-8 * tau) * cosf(15 * tau);
    lv_obj_set_style_transform_scale(var, (int32_t)(256 * s), 0);
    lv_obj_set_style_opa(var, (lv_opa_t)(255 * clampf(tau / 0.12f)), 0);
}

static void spring_done(lv_anim_t *a)
{
    lv_obj_set_style_transform_scale(a->var, 256, 0);
    lv_obj_set_style_opa(a->var, LV_OPA_COVER, 0);
}

static void spring_start(lv_obj_t *o, int amp, uint32_t delay)
{
    lv_obj_set_style_transform_pivot_x(o, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(o, LV_PCT(50), 0);
    lv_obj_set_style_transform_scale(o, (int32_t)(256 * (1 - amp / 100.0f)), 0);
    lv_obj_set_style_opa(o, LV_OPA_TRANSP, 0);
    lv_anim_delete(o, spring_exec);
    start_anim(o, spring_exec, (void *)(intptr_t)amp, 0, 600, 600, delay, lv_anim_path_linear, spring_done);
}

void fx_spring(lv_obj_t *o, uint32_t delay) { if (o) spring_start(o, 60, delay); }

void fx_spring_children(lv_obj_t *parent, uint32_t stagger)
{
    if (!parent) return;
    uint32_t n = lv_obj_get_child_count(parent), k = 0;
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(parent, (int32_t)i);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
        fx_spring(c, stagger * k++);
    }
}

static void pop_exec(void *var, int32_t t) { lv_obj_set_style_transform_scale(var, 154 + (256 - 154) * t / 1000, 0); }
static void pop_done(lv_anim_t *a) { lv_obj_set_style_transform_scale(a->var, 256, 0); }

void fx_pop(lv_obj_t *o, uint32_t delay)
{
    if (!o) return;
    lv_obj_set_style_transform_pivot_x(o, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(o, LV_PCT(50), 0);
    lv_obj_set_style_transform_scale(o, 154, 0);
    start_1000(o, pop_exec, 0, 420, delay, ui_path_spring, pop_done);
}

static void bounce_exec(void *var, int32_t t)
{
    int32_t h = anim_arg(var, bounce_exec);
    lv_obj_set_style_translate_y(var, (int32_t)(-(float)h * sinf(PI_F * (float)t / 1000.0f)), 0);
}

void fx_bounce(lv_obj_t *o, int32_t height, uint32_t delay)
{
    if (!o) return;
    start_1000(o, bounce_exec, height, 420, delay, lv_anim_path_ease_in_out, slide_done);
}

static void jolt_exec(void *var, int32_t ms)
{
    int32_t amp = anim_arg(var, jolt_exec);
    float tau = ms / 1000.0f;
    lv_obj_set_style_translate_y(var, (int32_t)(amp * expf(-7 * tau) * sinf(26 * tau)), 0);
}

void fx_jolt(lv_obj_t *o, int32_t amp, uint32_t ms, uint32_t delay)
{
    if (!o) return;
    lv_anim_delete(o, jolt_exec);
    start_anim(o, jolt_exec, (void *)(intptr_t)amp, 0, (int32_t)ms, ms, delay, lv_anim_path_linear, slide_done);
}

void fx_words(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int32_t y, uint32_t delay, uint32_t stagger)
{
    if (!parent || !text) return;
    char buf[96];
    snprintf(buf, sizeof buf, "%s", text);
    lv_obj_t *words[8];
    int32_t widths[8], n = 0, total = 0;
    const int32_t gap = 7;
    for (char *w = strtok(buf, " "); w && n < 8; w = strtok(NULL, " ")) {
        lv_obj_t *l = ui_label(parent, font, color, w);
        lv_obj_add_flag(l, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_update_layout(l);
        widths[n] = lv_obj_get_width(l);
        total += widths[n] + (n ? gap : 0);
        words[n++] = l;
    }
    int32_t x = CENTER - total / 2;
    for (int32_t i = 0; i < n; i++) {
        lv_obj_set_pos(words[i], x, y);
        x += widths[i] + gap;
        spring_start(words[i], i == n - 1 ? 75 : 60, delay + stagger * (uint32_t)i);
    }
}

/* ---- fly: an image from one centre to another, scaling on the way ---- */
typedef struct { int32_t x0, y0, x1, y1, s0, s1; bool twirl; } fly_t;

static void fly_exec(void *var, int32_t t)
{
    lv_anim_t *a = lv_anim_get(var, fly_exec);
    if (!a) return;
    fly_t *f = a->user_data;
    float q = t / 1000.0f;
    float x = f->x0 + (f->x1 - f->x0) * ease_in_out(q);
    float y = f->y0 + (f->y1 - f->y0) * ease_out_back(q, 1.25f);
    int32_t s = (int32_t)(f->s0 + (f->s1 - f->s0) * ease_in_out(q));
    lv_obj_t *img = var;
    int32_t w = lv_obj_get_width(img), h = lv_obj_get_height(img);
    lv_obj_set_pos(img, (int32_t)x - w / 2, (int32_t)y - h / 2);
    lv_image_set_scale(img, (uint32_t)(s < 16 ? 16 : s));
    if (f->twirl) lv_image_set_rotation(img, (int32_t)(-0.25f * sinf(q * PI_F) * (1 - q) * 573));
}

void fx_fly(lv_obj_t *img, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t scale0, int32_t scale1, uint32_t ms, uint32_t delay, bool twirl)
{
    if (!img) return;
    fly_t *f = lv_malloc(sizeof(fly_t));
    *f = (fly_t){ x0, y0, x1, y1, scale0, scale1, twirl };
    lv_obj_update_layout(img);
    int32_t w = lv_obj_get_width(img), h = lv_obj_get_height(img);
    lv_obj_set_pos(img, x0 - w / 2, y0 - h / 2);
    lv_image_set_scale(img, (uint32_t)(scale0 < 16 ? 16 : scale0));
    lv_anim_delete(img, fly_exec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, img);
    lv_anim_set_exec_cb(&a, fly_exec);
    lv_anim_set_user_data(&a, f);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_early_apply(&a, false);
    lv_anim_set_deleted_cb(&a, free_anim_data);
    lv_anim_start(&a);
}

/* ---- iris: the pet is clipped by a circle that grows from nothing ---- */
typedef struct { lv_obj_t *pet, *parent; int32_t x, y, d; } iris_t;

static void iris_exec(void *var, int32_t t)
{
    iris_t *r = lv_obj_get_user_data(var);
    if (!r) return;
    int32_t s = (int32_t)(r->d * ease_out(t / 1000.0f));
    if (s < 2) s = 2;
    int32_t off = (r->d - s) / 2;
    lv_obj_set_size(var, s, s);
    lv_obj_set_pos(var, r->x + off, r->y + off);
    lv_obj_set_pos(r->pet, -off, -off);
}

static void iris_done(lv_anim_t *a)
{
    lv_obj_t *clip = a->var;
    iris_t *r = lv_obj_get_user_data(clip);
    if (r && lv_obj_is_valid(r->pet)) {
        lv_obj_set_parent(r->pet, r->parent);
        lv_obj_set_pos(r->pet, r->x, r->y);
        lv_obj_move_to_index(r->pet, lv_obj_get_index(clip));
    }
    lv_obj_delete(clip);
}

void fx_iris(lv_obj_t *pet, uint32_t ms, uint32_t delay)
{
    if (!pet) return;
    lv_obj_t *parent = lv_obj_get_parent(pet);
    lv_obj_update_layout(pet);   /* a pet placed a moment ago has no position yet */
    iris_t *r = lv_malloc(sizeof(iris_t));
    r->pet = pet;
    r->parent = parent;
    r->x = lv_obj_get_x(pet);
    r->y = lv_obj_get_y(pet);
    r->d = lv_obj_get_width(pet);
    lv_obj_t *clip = loose(parent);
    lv_obj_move_to_index(clip, lv_obj_get_index(pet) + 1);
    lv_obj_set_style_radius(clip, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(clip, true, 0);
    lv_obj_set_user_data(clip, r);
    lv_obj_add_event_cb(clip, free_user_data, LV_EVENT_DELETE, NULL);
    lv_obj_set_parent(pet, clip);
    iris_exec(clip, 0);
    start_anim(clip, iris_exec, NULL, 0, 1000, ms, delay, lv_anim_path_linear, iris_done);
}

/* ================================================================ small touches */
void fx_ripple(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint32_t color)
{
    fx_glow_ring(parent, cx, cy, r0, r1, color, 520, 0);
}

/* The screen-sized thing `around` lives in, and its middle there. */
static lv_obj_t *whole_of(lv_obj_t *around, int32_t *cx, int32_t *cy)
{
    lv_obj_t *p = lv_obj_get_parent(around);
    while (p && lv_obj_get_parent(p) && (lv_obj_get_width(p) < SCREEN_W || lv_obj_get_height(p) < SCREEN_H)) p = lv_obj_get_parent(p);
    if (!p) return NULL;
    lv_area_t a, pa;
    lv_obj_get_coords(around, &a);
    lv_obj_get_coords(p, &pa);
    *cx = (a.x1 + a.x2) / 2 - pa.x1 + lv_obj_get_scroll_x(p);
    *cy = (a.y1 + a.y2) / 2 - pa.y1 + lv_obj_get_scroll_y(p);
    return p;
}

void fx_ripple_from(lv_obj_t *around, int32_t r0, int32_t r1, uint32_t color)
{
    int32_t cx, cy;
    lv_obj_t *p = around ? whole_of(around, &cx, &cy) : NULL;
    if (p) fx_ripple(p, cx, cy, r0, r1, color);
}

void fx_tick_pop(lv_obj_t *around, int32_t r, uint32_t color)
{
    int32_t cx, cy;
    lv_obj_t *p = around ? whole_of(around, &cx, &cy) : NULL;
    if (!p) return;
    fx_glow_ring(p, cx, cy, r, r + 22, color, 460, 0);
    fx_glow_rays(p, cx, cy, r + 8, r + 30, 8, color, 60);
}

void fx_twinkle(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color, uint32_t ms)
{
    fx_glow_sparkles(parent, cx, cy, radius, n, color, ms);
}

typedef struct { int from, to; char fmt[32]; } count_t;

static void count_exec(void *var, int32_t t)
{
    lv_anim_t *a = lv_anim_get(var, count_exec);
    if (!a) return;
    count_t *c = a->user_data;
    char s[48];
    snprintf(s, sizeof s, c->fmt, c->from + (c->to - c->from) * t / 1000);
    lv_label_set_text(var, s);
}

void fx_count(lv_obj_t *label, int from, int to, const char *fmt, uint32_t ms)
{
    if (!label) return;
    count_t *c = lv_malloc(sizeof(count_t));
    c->from = from;
    c->to = to;
    snprintf(c->fmt, sizeof c->fmt, "%s", fmt);
    lv_anim_delete(label, count_exec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, label);
    lv_anim_set_exec_cb(&a, count_exec);
    lv_anim_set_user_data(&a, c);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_early_apply(&a, false);
    lv_anim_set_deleted_cb(&a, free_anim_data);
    lv_anim_start(&a);
}
