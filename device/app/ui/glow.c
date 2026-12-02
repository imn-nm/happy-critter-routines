/*
 * Glow: effects made of little square lights on a grid, for an OLED.
 *
 * The whole screen is a 47 x 47 grid of lights, 10 px apart, all of them off (true black costs an
 * OLED nothing and shows nothing). An effect switches lights on; every light then fades by itself
 * over a few frames. That afterglow is the whole look: a moving point leaves a tail, a ring leaves
 * a shimmer behind its edge, a sparkle blooms and melts away. A light is white-hot when it is
 * first lit and cools to its own colour as it fades.
 *
 * One layer per parent, made when the first effect asks for it and gone when the last light is
 * out. It redraws only the box of lights that are on.
 */
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "../hal.h"
#include <math.h>
#include <string.h>

#define GLOW_P 10                     /* the grid's pitch */
#define GLOW_N ((SCREEN_W + GLOW_P - 1) / GLOW_P)
#define GLOW_DOT 6                    /* a light, and a hot one */
#define GLOW_HOT 8
#define GLOW_MS 40                    /* a frame */
#define GLOW_FADE 172                 /* what is left of a light after a frame, of 256 */
#define GLOW_OFF 26                   /* dimmer than this is off */
#define GLOW_EMIT 28
#define GLOW_PART 110
#define GLOW_CREAM 7
#define GLOW_LIME 8
#define PI_F 3.14159265f

static const uint32_t PALETTE[9] = { C_LAVENDER, C_MINT, 0xEAB5DE, C_CORAL, C_SKY, 0xF7945A, C_BUTTER, 0xFFFFF0, C_LIME };

typedef enum { GE_NONE, GE_RING, GE_SPARKLE, GE_SHOOT, GE_ROCKET, GE_RAIN } glow_kind_t;
typedef struct {
    uint8_t kind, hue, density;
    int16_t cx, cy, r0, r1, n;
    int32_t t0, dur;
    float last;
} glow_emit_t;
typedef struct { float x, y, vx, vy, g, k; int16_t life, age; uint8_t hue, on; } glow_part_t;
typedef struct {
    lv_obj_t *obj;
    lv_timer_t *timer;
    int32_t t;
    uint8_t lum[GLOW_N * GLOW_N], hue[GLOW_N * GLOW_N];
    glow_emit_t em[GLOW_EMIT];
    glow_part_t pt[GLOW_PART];
    int16_t bx1, by1, bx2, by2;   /* the box of lights that were on last frame (bx2 < bx1: none) */
} glow_t;

static uint32_t rnd(uint32_t n) { return n ? hal_random_u32() % n : 0; }
static float frand(void) { return (float)rnd(10000) / 10000.0f; }
static uint8_t any_hue(void) { return (uint8_t)rnd(7); }
static uint8_t hue_of(uint32_t color)
{
    if (!color) return FX_GLOW_PARTY;
    for (uint8_t i = 0; i < 9; i++) if (PALETTE[i] == color) return i;
    return GLOW_CREAM;
}

static void light(glow_t *g, int gx, int gy, int lum, uint8_t hue)
{
    if (gx < 0 || gy < 0 || gx >= GLOW_N || gy >= GLOW_N || lum <= GLOW_OFF) return;
    /* the screen is round */
    int dx = gx * GLOW_P + GLOW_P / 2 - CENTER, dy = gy * GLOW_P + GLOW_P / 2 - CENTER;
    if (dx * dx + dy * dy > 228 * 228) return;
    int i = gy * GLOW_N + gx;
    if (lum > 255) lum = 255;
    if (lum > g->lum[i]) { g->lum[i] = (uint8_t)lum; g->hue[i] = hue == FX_GLOW_PARTY ? any_hue() : hue; }
}
static void light_px(glow_t *g, float x, float y, int lum, uint8_t hue) { light(g, (int)floorf(x / GLOW_P), (int)floorf(y / GLOW_P), lum, hue); }

static glow_part_t *part(glow_t *g)
{
    for (int i = 0; i < GLOW_PART; i++) if (!g->pt[i].on) { memset(&g->pt[i], 0, sizeof g->pt[i]); g->pt[i].on = 1; return &g->pt[i]; }
    return NULL;
}

/* n lights fly out from a point, slow in the air and fall. */
static void shoot(glow_t *g, float cx, float cy, int n, float speed, uint8_t hue, float gravity, int life)
{
    for (int i = 0; i < n; i++) {
        glow_part_t *p = part(g);
        if (!p) return;
        float a = frand() * 2 * PI_F, v = speed * (0.35f + 0.65f * frand());
        p->x = cx; p->y = cy;
        p->vx = v * cosf(a); p->vy = v * sinf(a) - speed * 0.25f;
        p->g = gravity; p->k = 2.0f;
        p->life = (int16_t)(life * (0.7f + 0.6f * frand()));
        p->hue = hue == FX_GLOW_PARTY ? any_hue() : hue;
    }
}

/* A sparkle on the grid, a frame pair at a time: a point, a plus, a diamond, its four tips. */
static void sparkle(glow_t *g, int gx, int gy, int phase, uint8_t hue)
{
    static const int8_t AX[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    static const int8_t DG[4][2] = { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
    switch (phase) {
    case 0: light(g, gx, gy, 255, hue); break;
    case 1:
        light(g, gx, gy, 255, hue);
        for (int i = 0; i < 4; i++) light(g, gx + AX[i][0], gy + AX[i][1], 230, hue);
        break;
    case 2:
        for (int i = 0; i < 4; i++) { light(g, gx + 2 * AX[i][0], gy + 2 * AX[i][1], 255, hue); light(g, gx + DG[i][0], gy + DG[i][1], 190, hue); }
        break;
    case 3:
        for (int i = 0; i < 4; i++) light(g, gx + 3 * AX[i][0], gy + 3 * AX[i][1], 170, hue);
        break;
    default: break;
    }
}


static bool emit(glow_t *g, glow_emit_t *e)
{
    int32_t tau = g->t - e->t0;
    if (tau < 0) return true;
    switch (e->kind) {
    case GE_RING: {
        float q = (float)tau / (float)e->dur;
        if (q > 1) q = 1;
        float r = e->r0 + (e->r1 - e->r0) * (1 - (1 - q) * (1 - q));   /* fast, then it settles: it stays a ring */
        int lum = (int)(255 * (1 - powf(q, 1.6f)));
        /* every circle of lights the edge passed since last frame, thinned so it glitters */
        for (float rr = e->last + GLOW_P; rr <= r + 0.01f; rr += GLOW_P) {
            int n = (int)(2 * PI_F * rr / GLOW_P) + 1;
            for (int i = 0; i < n; i++) {
                if (rnd(100) >= e->density) continue;
                float a = i * 2 * PI_F / n;
                light_px(g, e->cx + rr * cosf(a), e->cy + rr * sinf(a), lum, e->hue);
            }
            e->last = rr;
        }
        return q < 1;
    }
    case GE_SPARKLE: {
        int phase = tau / (2 * GLOW_MS);
        sparkle(g, e->cx / GLOW_P, e->cy / GLOW_P, phase, e->hue);
        return phase < 4;
    }
    case GE_SHOOT:
        shoot(g, e->cx, e->cy, e->n, e->r0, e->hue, 520, 26);
        return false;
    case GE_ROCKET: {
        /* up from the foot of the screen, then it opens */
        float q = (float)tau / (float)e->dur;
        if (q < 1) {
            float y = e->r0 + (e->cy - e->r0) * (1 - (1 - q) * (1 - q));
            light_px(g, e->cx, y, 255, GLOW_CREAM);
            return true;
        }
        uint8_t hue = e->hue == FX_GLOW_PARTY ? any_hue() : e->hue;
        shoot(g, e->cx, e->cy, e->n, 230, hue, 190, 30);
        shoot(g, e->cx, e->cy, e->n / 3, 110, GLOW_CREAM, 190, 22);
        for (int p = 0; p < 3; p++) sparkle(g, e->cx / GLOW_P, e->cy / GLOW_P, p, GLOW_CREAM);
        return false;
    }
    case GE_RAIN:
        if (tau > e->dur) return false;
        for (int i = 0; i < e->n; i++) {
            if (rnd(100) >= e->density) continue;
            glow_part_t *p = part(g);
            if (!p) break;
            p->x = 30 + frand() * (SCREEN_W - 60); p->y = 6;
            p->vx = (frand() - 0.5f) * 40; p->vy = 110 + frand() * 120;
            p->g = 60; p->k = 0;
            p->life = 70;
            p->hue = e->hue == FX_GLOW_PARTY ? any_hue() : e->hue;
        }
        return true;
    default: return false;
    }
}

static void glow_area(const glow_t *g, lv_area_t *a)
{
    lv_area_t c;
    lv_obj_get_coords(g->obj, &c);
    a->x1 = c.x1 + g->bx1 * GLOW_P; a->y1 = c.y1 + g->by1 * GLOW_P;
    a->x2 = c.x1 + (g->bx2 + 1) * GLOW_P; a->y2 = c.y1 + (g->by2 + 1) * GLOW_P;
}

static void glow_tick(lv_timer_t *timer)
{
    glow_t *g = lv_timer_get_user_data(timer);
    g->t += GLOW_MS;
    bool busy = false;
    /* every light fades */
    for (int i = 0; i < GLOW_N * GLOW_N; i++) {
        if (!g->lum[i]) continue;
        int l = g->lum[i] * GLOW_FADE >> 8;
        g->lum[i] = (uint8_t)(l > GLOW_OFF ? l : 0);
    }
    for (int i = 0; i < GLOW_EMIT; i++) {
        if (g->em[i].kind == GE_NONE) continue;
        if (emit(g, &g->em[i])) busy = true;
        else g->em[i].kind = GE_NONE;
    }
    const float dt = GLOW_MS / 1000.0f;
    for (int i = 0; i < GLOW_PART; i++) {
        glow_part_t *p = &g->pt[i];
        if (!p->on) continue;
        p->vy += p->g * dt;
        p->vx -= p->vx * p->k * dt;
        p->vy -= p->vy * p->k * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        if (++p->age >= p->life || p->y > SCREEN_H + GLOW_P) { p->on = 0; continue; }
        light_px(g, p->x, p->y, 255 - 190 * p->age / p->life, p->hue);
        busy = true;
    }
    /* redraw the box of what was on and what is on now */
    lv_area_t before = { 0, 0, -1, -1 };
    bool had = g->bx2 >= g->bx1;
    if (had) glow_area(g, &before);
    g->bx1 = g->by1 = GLOW_N; g->bx2 = g->by2 = -1;
    for (int y = 0; y < GLOW_N; y++) {
        for (int x = 0; x < GLOW_N; x++) {
            if (!g->lum[y * GLOW_N + x]) continue;
            if (x < g->bx1) g->bx1 = (int16_t)x;
            if (x > g->bx2) g->bx2 = (int16_t)x;
            if (y < g->by1) g->by1 = (int16_t)y;
            if (y > g->by2) g->by2 = (int16_t)y;
        }
    }
    bool has = g->bx2 >= g->bx1;
    if (had) lv_obj_invalidate_area(g->obj, &before);
    if (has) { lv_area_t now; glow_area(g, &now); lv_obj_invalidate_area(g->obj, &now); }
    if (!busy && !has) lv_obj_delete(g->obj);   /* the last light is out (glow_gone ends the timer) */
}

static void glow_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    glow_t *g = lv_obj_get_user_data(obj);
    if (!g || g->bx2 < g->bx1) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    /* only the rows and columns in the strip being drawn */
    int y1 = (layer->_clip_area.y1 - c.y1) / GLOW_P, y2 = (layer->_clip_area.y2 - c.y1) / GLOW_P;
    int x1 = (layer->_clip_area.x1 - c.x1) / GLOW_P, x2 = (layer->_clip_area.x2 - c.x1) / GLOW_P;
    if (y1 < g->by1) y1 = g->by1;
    if (y2 > g->by2) y2 = g->by2;
    if (x1 < g->bx1) x1 = g->bx1;
    if (x2 > g->bx2) x2 = g->bx2;
    for (int y = y1; y <= y2; y++) {
        for (int x = x1; x <= x2; x++) {
            int l = g->lum[y * GLOW_N + x];
            if (!l) continue;
            uint32_t col = PALETTE[g->hue[y * GLOW_N + x] % 9];
            int size = GLOW_DOT;
            if (l > 200) {
                /* white-hot when it is first lit */
                int w = (l - 200) * 3;   /* 0..165 of 256 towards cream */
                int r = ((col >> 16) & 255), gr = ((col >> 8) & 255), b = (col & 255);
                r += (255 - r) * w >> 8; gr += (255 - gr) * w >> 8; b += (240 - b) * w >> 8;
                d.bg_color = lv_color_make((uint8_t)r, (uint8_t)gr, (uint8_t)b);
                d.bg_opa = LV_OPA_COVER;
                size = GLOW_HOT;
            } else {
                d.bg_color = lv_color_hex(col);
                d.bg_opa = (lv_opa_t)(l + (255 - l) / 5);
            }
            int32_t px = c.x1 + x * GLOW_P + (GLOW_P - size) / 2, py = c.y1 + y * GLOW_P + (GLOW_P - size) / 2;
            lv_area_t a = { px, py, px + size - 1, py + size - 1 };
            lv_draw_rect(layer, &d, &a);
        }
    }
}

static void glow_gone(lv_event_t *e)
{
    glow_t *g = lv_obj_get_user_data(lv_event_get_target(e));
    if (!g) return;
    lv_timer_delete(g->timer);
    lv_free(g);
}

/* The parent's layer of lights, on top of everything else in it. */
static glow_t *glow_for(lv_obj_t *parent)
{
    if (!parent) return NULL;
    uint32_t n = lv_obj_get_child_count(parent);
    for (uint32_t i = n; i-- > 0;) {
        lv_obj_t *o = lv_obj_get_child(parent, (int32_t)i);
        uint32_t ne = lv_obj_get_event_count(o);
        for (uint32_t k = 0; k < ne; k++) {
            if (lv_event_dsc_get_cb(lv_obj_get_event_dsc(o, k)) == glow_draw) {
                lv_obj_move_foreground(o);
                return lv_obj_get_user_data(o);
            }
        }
    }
    glow_t *g = lv_malloc_zeroed(sizeof(glow_t));
    if (!g) return NULL;
    lv_obj_t *o = ui_box(parent);
    lv_obj_add_flag(o, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_size(o, SCREEN_W, SCREEN_H);
    g->obj = o;
    g->bx1 = 0; g->bx2 = -1;
    lv_obj_set_user_data(o, g);
    lv_obj_add_event_cb(o, glow_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, glow_gone, LV_EVENT_DELETE, NULL);
    g->timer = lv_timer_create(glow_tick, GLOW_MS, g);
    return g;
}

static glow_emit_t *add(lv_obj_t *parent, glow_kind_t kind, int32_t cx, int32_t cy, uint32_t color, uint32_t delay)
{
    glow_t *g = glow_for(parent);
    if (!g) return NULL;
    for (int i = 0; i < GLOW_EMIT; i++) {
        glow_emit_t *e = &g->em[i];
        if (e->kind != GE_NONE) continue;
        memset(e, 0, sizeof *e);
        e->kind = (uint8_t)kind;
        e->cx = (int16_t)cx; e->cy = (int16_t)cy;
        e->hue = hue_of(color);
        if (kind == GE_SPARKLE && e->hue == FX_GLOW_PARTY) e->hue = any_hue();   /* a sparkle is one colour */
        e->t0 = g->t + (int32_t)delay;
        return e;
    }
    return NULL;
}

void fx_glow_ring(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint32_t color, uint32_t ms, uint32_t delay_ms)
{
    glow_emit_t *e = add(parent, GE_RING, cx, cy, color, delay_ms);
    if (!e) return;
    e->r0 = (int16_t)r0; e->r1 = (int16_t)r1;
    e->dur = (int32_t)(ms ? ms : 600);
    e->last = (float)r0 - GLOW_P;
    e->density = 30;
}

void fx_glow_sparkle(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms)
{
    add(parent, GE_SPARKLE, cx, cy, color, delay_ms);
}

void fx_glow_sparkles(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color, uint32_t ms)
{
    for (int i = 0; i < n; i++) {
        float a = frand() * 2 * PI_F, d = (float)radius * (0.5f + 0.5f * frand());
        fx_glow_sparkle(parent, cx + (int32_t)(d * cosf(a)), cy + (int32_t)(d * sinf(a)), color, ms ? rnd(ms) : 0);
    }
}

void fx_glow_shoot(lv_obj_t *parent, int32_t cx, int32_t cy, int n, int32_t speed, uint32_t color, uint32_t delay_ms)
{
    glow_emit_t *e = add(parent, GE_SHOOT, cx, cy, color, delay_ms);
    if (!e) return;
    e->n = (int16_t)n;
    e->r0 = (int16_t)speed;
}

void fx_glow_firework(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms)
{
    glow_emit_t *e = add(parent, GE_ROCKET, cx, cy, color, delay_ms);
    if (!e) return;
    e->r0 = 440;          /* it rises from here */
    e->dur = 360;
    e->n = 26;
}

void fx_glow_rain(lv_obj_t *parent, uint32_t color, uint32_t ms, uint32_t delay_ms)
{
    glow_emit_t *e = add(parent, GE_RAIN, 0, 0, color, delay_ms);
    if (!e) return;
    e->dur = (int32_t)ms;
    e->n = 2;
    e->density = 32;
}
