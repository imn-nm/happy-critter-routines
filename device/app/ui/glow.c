/*
 * Sparks: the graphics of a celebration, drawn smooth.
 *
 * (Until 2026-12-07 this was a 47 x 47 grid of little square lights, made for the screens of LED
 * dots. On the solid screens they read as noise: squares scattered over the words. The user:
 * "more polished ... delightful animations like in the Apple Watch".)
 *
 * A few shapes, each made once as a picture of how much of every pixel it covers and laid down in
 * its colour (cheap on the board, where LVGL's arcs, slanted lines and little round boxes are
 * dear): round dots, short round-ended dashes at every 15 degrees, four-point sparkles, a soft
 * bloom of light. From them:
 *   a bloom     a breath of light behind the moment, gone in half a second
 *   a ring      a thin circle that opens fast, slows and thins away
 *   rays        dashes that leap out from a circle, shorten to dots and go
 *   confetti    dots and paper strips thrown out, slowed by the air, tumbling as they fall
 *   sparkles    four-point stars that swell a touch too far, settle and shrink
 *   fireworks   a point climbs with a tail, opens into a round of sparks that cool and flicker
 *   rain        confetti drifting down, swaying
 * Everything moves by the clock, not by the frame, so it is the same motion at 60 frames a second
 * in the simulator and at 20 on the board.
 *
 * One layer per parent, made when the first effect asks and gone when the last piece is: on top of
 * everything in it, or (fx_glow_under) just under the words and buttons, so the joy happens in the
 * room and what the child reads stays clean. It redraws only the box of what is showing.
 */
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "../hal.h"
#include <math.h>
#include <string.h>

#define PI_F 3.14159265f
#define CREAM 0xFFFFF0
#define SPARK_MS 16
#define SPARK_MAX 200

/* ================================================================ the shapes */
typedef struct { lv_image_dsc_t img; uint8_t *px; int16_t w, h; } sprite_t;

#define DOTS 11             /* radius 1.0 to 6.0 in halves */
#define CAP_ROTS 12         /* every 15 degrees (a dash looks the same turned half round) */
#define CAP_LENS 4
#define CAP_BOX 19
#define STAR_MIN 3
#define STAR_MAX 28
#define STAR_SHAPES 4       /* a sparkle's four faces: a glint, a four-point star, an eight-point one, a soft diamond */
static const float CAP_LEN[CAP_LENS] = { 16, 12, 8, 5 };
#define CAP_W 4.6f

static sprite_t dot_spr[DOTS], cap_spr[CAP_LENS][CAP_ROTS], star_spr[STAR_SHAPES][STAR_MAX - STAR_MIN + 1];
static bool shapes_made;

static bool sprite_alloc(sprite_t *s, int w, int h)
{
    s->px = lv_malloc_zeroed((size_t)w * h);
    if (!s->px) return false;
    s->w = (int16_t)w;
    s->h = (int16_t)h;
    s->img.header.magic = LV_IMAGE_HEADER_MAGIC;
    s->img.header.cf = LV_COLOR_FORMAT_A8;
    s->img.header.w = (uint16_t)w;
    s->img.header.h = (uint16_t)h;
    s->img.header.stride = (uint16_t)w;
    s->img.data = s->px;
    s->img.data_size = (uint32_t)(w * h);
    return true;
}

static uint8_t cover8(float c) { return c <= 0 ? 0 : c >= 1 ? 255 : (uint8_t)(c * 255); }

static void shapes_make(void)
{
    if (shapes_made) return;
    shapes_made = true;
    /* dots: how far inside the edge a pixel's middle is */
    for (int i = 0; i < DOTS; i++) {
        float r = 1.0f + i * 0.5f;
        int n = 2 * (int)ceilf(r) + 3;
        if (!sprite_alloc(&dot_spr[i], n, n)) continue;
        float c = (n - 1) / 2.0f;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            float dx = x - c, dy = y - c;
            dot_spr[i].px[y * n + x] = cover8(r + 0.5f - sqrtf(dx * dx + dy * dy));
        }
    }
    /* dashes: how far from the stroke's middle line, the ends round */
    for (int l = 0; l < CAP_LENS; l++) {
        float half = (CAP_LEN[l] - CAP_W) / 2;
        if (half < 0) half = 0;
        for (int k = 0; k < CAP_ROTS; k++) {
            sprite_t *s = &cap_spr[l][k];
            if (!sprite_alloc(s, CAP_BOX, CAP_BOX)) continue;
            float a = k * PI_F / CAP_ROTS, ux = cosf(a), uy = sinf(a), c = (CAP_BOX - 1) / 2.0f;
            for (int y = 0; y < CAP_BOX; y++) for (int x = 0; x < CAP_BOX; x++) {
                float dx = x - c, dy = y - c, along = dx * ux + dy * uy;
                if (along > half) along = half;
                if (along < -half) along = -half;
                float ex = dx - along * ux, ey = dy - along * uy;
                s->px[y * CAP_BOX + x] = cover8(CAP_W / 2 + 0.5f - sqrtf(ex * ex + ey * ey));
            }
        }
    }
    /* sparkles, in four faces a twinkle turns through (draw_part): a thin glint, the four-point star
     * with hollow sides and a round heart, the same with four short points between (eight in all),
     * and a soft diamond. Nine samples a pixel. */
    for (int f = 0; f < STAR_SHAPES; f++) for (int r = STAR_MIN; r <= STAR_MAX; r++) {
        sprite_t *s = &star_spr[f][r - STAR_MIN];
        int n = 2 * r + 3;
        if (!sprite_alloc(s, n, n)) continue;
        float c = (n - 1) / 2.0f, R = (float)r + 0.5f;
        const float pinch = f == 0 ? 5.5f : f == 3 ? 0.9f : 2.6f;
        const float core = (f == 0 ? 0.15f : f == 3 ? 0.0f : 0.24f) * R, reach = f == 3 ? 0.8f * R : R;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            int in = 0;
            for (int sy = 0; sy < 3; sy++) for (int sx = 0; sx < 3; sx++) {
                float dx = x - c + (sx - 1) / 3.0f, dy = y - c + (sy - 1) / 3.0f;
                float ax = fabsf(dx) / reach, ay = fabsf(dy) / reach;
                bool hit = ax + ay + pinch * sqrtf(ax * ay) <= 1 || dx * dx + dy * dy <= core * core;
                if (!hit && f == 2) {   /* the points between: the same star, turned an eighth and shorter */
                    float bx = fabsf(dx + dy) * 0.7071f / (0.72f * R), by = fabsf(dx - dy) * 0.7071f / (0.72f * R);
                    hit = bx + by + 2.6f * sqrtf(bx * by) <= 1;
                }
                if (hit) in++;
            }
            s->px[y * n + x] = (uint8_t)(in * 255 / 9);
        }
    }
}

static const sprite_t *dot_for(float r)
{
    int i = (int)lroundf((r - 1.0f) * 2);
    return &dot_spr[i < 0 ? 0 : i >= DOTS ? DOTS - 1 : i];
}

/* ================================================================ the pieces */
typedef enum { K_NONE, K_BLOOM, K_RING, K_RAY, K_CONF, K_SPARK, K_ROCKET, K_STAR } kind_t;
typedef struct {
    uint8_t kind, shape, loop, rot;   /* shape: 0 dot, 1 strip; rot: a ray's heading in 15-degree steps */
    uint32_t color;
    int32_t t0, life;                 /* ms on the layer's clock */
    float x, y, vx, vy, g, k;         /* where it starts and how it flies (ring, ray: vx, vy are r0, r1) */
    float size, spin, phase, flip, sway;
} part_t;

typedef struct {
    lv_obj_t *obj;
    lv_timer_t *timer;
    uint32_t born;
    int32_t t, ox, oy;
    part_t pt[SPARK_MAX];
    lv_area_t box;                    /* what was showing last frame, in the layer's own coordinates */
    bool has, pinned;                 /* pinned: it keeps its place among the parent's children */
    sprite_t bloom;                   /* this layer's bloom, made when one is asked for */
    int32_t bloom_r;
} glow_t;

static uint32_t rnd(uint32_t n) { return n ? hal_random_u32() % n : 0; }
static float frand(void) { return (float)rnd(10000) / 10000.0f; }
static float clampf(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease_out(float t) { t = 1 - clampf(t); return 1 - t * t * t; }
static float ease_in(float t) { t = clampf(t); return t * t; }
static float ease_out_expo(float t) { return t >= 1 ? 1 : 1 - powf(2, -10 * clampf(t)); }
static float ease_out_back(float t) { t = clampf(t) - 1; return t * t * (2.7f * t + 1.7f) + 1; }
static uint32_t party(void) { return FX_BRAND[rnd(7)]; }
static lv_color_t mix(uint32_t a, uint32_t b, float t)
{
    t = clampf(t);
    int r = (int)(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t);
    int g = (int)(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t);
    int bl = (int)((a & 255) * (1 - t) + (b & 255) * t);
    return lv_color_make((uint8_t)r, (uint8_t)g, (uint8_t)bl);
}

static part_t *part(glow_t *g, kind_t kind, uint32_t delay)
{
    for (int i = 0; i < SPARK_MAX; i++) {
        part_t *p = &g->pt[i];
        if (p->kind != K_NONE) continue;
        memset(p, 0, sizeof *p);
        p->kind = (uint8_t)kind;
        p->t0 = g->t + (int32_t)delay;
        return p;
    }
    return NULL;
}

/* Thrown, slowed by the air, pulled down. */
static void fly(const part_t *p, float tau, float *x, float *y)
{
    if (tau < 0) tau = 0;
    if (p->k < 0.01f) {
        *x = p->x + p->vx * tau;
        *y = p->y + p->vy * tau + 0.5f * p->g * tau * tau;
    } else {
        float e = expf(-p->k * tau);
        *x = p->x + p->vx / p->k * (1 - e);
        *y = p->y + p->vy / p->k * (1 - e) + p->g / p->k * (tau - (1 - e) / p->k);
    }
    if (p->sway != 0) *x += sinf(tau * 2.2f + p->phase) * p->sway;
}

static void rain_start(part_t *p, int32_t now, bool first)
{
    p->x = 34 + frand() * (SCREEN_W - 68);
    p->y = -10;
    p->vx = 0;
    p->vy = 70 + frand() * 60;
    p->g = 0;
    p->k = 0;
    p->sway = 6 + frand() * 8;
    p->phase = frand() * 6.28f;
    p->shape = frand() < 0.6f;
    p->size = 2.0f + frand() * 1.5f;
    p->spin = (frand() < 0.5f ? -1 : 1) * (3 + frand() * 5);
    p->flip = 3 + frand() * 5;
    p->life = (int32_t)((SCREEN_H + 24) / p->vy * 1000);
    if (!first) p->t0 = now;
}

/* A sparkle that keeps coming back: somewhere new round its centre (vx, vy; g: how far out), after a pause. */
static void star_start(part_t *p, int32_t now)
{
    float a = frand() * 2 * PI_F, d = p->g * (0.55f + 0.45f * frand());
    p->x = p->vx + d * cosf(a);
    p->y = p->vy + d * sinf(a);
    p->size = 7 + frand() * 6;
    p->phase = frand();
    p->t0 = now + 200 + (int32_t)rnd(2200);
}

/* Where a piece is now and how far it reaches from there: false when it is not showing. */
static bool place(const part_t *p, int32_t now, float *x, float *y, float *reach)
{
    if (p->kind == K_NONE || now < p->t0) return false;
    float tau = (now - p->t0) / 1000.0f, q = (float)(now - p->t0) / (float)p->life;
    switch (p->kind) {
    case K_BLOOM: *x = p->x; *y = p->y; *reach = p->size; return true;
    case K_RING: *x = p->x; *y = p->y; *reach = p->vx + (p->vy - p->vx) * ease_out(q) + 4; return true;
    case K_RAY: {
        float r = p->vx + (p->vy - p->vx) * ease_out_expo(q), a = p->rot * PI_F / 12;
        *x = p->x + r * cosf(a);
        *y = p->y + r * sinf(a);
        *reach = CAP_BOX / 2 + 1;
        return true;
    }
    case K_ROCKET:
        *x = p->x;
        *y = p->y + (p->vy - p->y) * ease_out(q);
        *reach = 40;
        return true;
    case K_SPARK: fly(p, tau, x, y); *reach = 26; return true;
    case K_STAR: *x = p->x; *y = p->y; *reach = p->size * 1.5f + 4; return true;
    default: fly(p, tau, x, y); *reach = CAP_BOX / 2 + 1; return true;
    }
}

/* ================================================================ drawing */
static void lay(lv_layer_t *layer, const sprite_t *s, float cx, float cy, lv_color_t color, float opa)
{
    if (!s || !s->px || opa <= 0.02f) return;
    lv_area_t a;
    a.x1 = (int32_t)lroundf(cx - (s->w - 1) / 2.0f);
    a.y1 = (int32_t)lroundf(cy - (s->h - 1) / 2.0f);
    a.x2 = a.x1 + s->w - 1;
    a.y2 = a.y1 + s->h - 1;
    if (!ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) return;
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &s->img;
    d.recolor = color;   /* a coverage picture takes its colour from here */
    d.recolor_opa = LV_OPA_COVER;
    d.opa = (lv_opa_t)(255 * clampf(opa));
    lv_draw_image(layer, &d, &a);
}

static void draw_part(glow_t *g, lv_layer_t *layer, const part_t *p, float ox, float oy)
{
    float x, y, reach;
    if (!place(p, g->t, &x, &y, &reach)) return;
    x += ox;
    y += oy;
    float tau = (g->t - p->t0) / 1000.0f, q = clampf((float)(g->t - p->t0) / (float)p->life);
    switch (p->kind) {
    case K_BLOOM: {
        /* up in a blink, then away */
        float o = q < 0.14f ? q / 0.14f : (1 - (q - 0.14f) / 0.86f) * (1 - (q - 0.14f) / 0.86f);
        lay(layer, &g->bloom, x, y, COL(p->color), 0.42f * o);
        break;
    }
    case K_RING: {
        float r = p->vx + (p->vy - p->vx) * ease_out(q), w = 1 + (p->size - 1) * (1 - q);
        lv_area_t a = { (int32_t)lroundf(x - r), (int32_t)lroundf(y - r), (int32_t)lroundf(x + r), (int32_t)lroundf(y + r) };
        if (r < 2 || !ui_in_strip(layer, a.x1, a.y1, a.x2, a.y2)) break;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_opa = LV_OPA_TRANSP;
        d.radius = LV_RADIUS_CIRCLE;
        d.border_color = COL(p->color);
        d.border_width = (int32_t)lroundf(w);
        d.border_opa = (lv_opa_t)(255 * powf(1 - q, 1.4f));
        if (d.border_opa > LV_OPA_MIN) lv_draw_rect(layer, &d, &a);
        break;
    }
    case K_RAY: {
        /* a dash that shortens to a dot as it lands */
        int len = q < 0.32f ? 0 : q < 0.55f ? 1 : q < 0.78f ? 2 : 3;
        if (p->shape && len < 3) len++;   /* the short ones in between */
        lay(layer, &cap_spr[len][p->rot % CAP_ROTS], x, y, COL(p->color), q > 0.7f ? (1 - q) / 0.3f : 1);
        break;
    }
    case K_CONF: {
        float o = clampf(tau / 0.06f) * (q > 0.68f ? (1 - q) / 0.32f : 1);
        if (!p->shape) { lay(layer, dot_for(p->size), x, y, COL(p->color), o); break; }
        /* a strip of paper: it turns, and shows its edge as it tumbles */
        float face = fabsf(cosf(p->flip * tau + p->phase));
        int rot = (int)(p->phase * 2 + p->spin * tau) % CAP_ROTS;
        if (rot < 0) rot += CAP_ROTS;
        lay(layer, &cap_spr[face > 0.62f ? 1 : face > 0.3f ? 2 : 3][rot], x, y, COL(p->color), o);
        break;
    }
    case K_SPARK: {
        /* white-hot, cooling to its colour; a short tail; it flickers out */
        lv_color_t c = mix(CREAM, p->color, tau / 0.22f);
        float o = q > 0.55f ? (1 - q) / 0.45f * (0.6f + 0.4f * sinf(tau * 46 + p->phase)) : 1;
        for (int k = 2; k >= 0; k--) {
            float tx, ty;
            if (tau - k * 0.034f < 0) continue;
            fly(p, tau - k * 0.034f, &tx, &ty);
            lay(layer, dot_for(p->size * (1 - 0.27f * k)), tx + ox, ty + oy, c, o * (1 - 0.34f * k));
        }
        break;
    }
    case K_ROCKET:
        for (int k = 3; k >= 0; k--) {
            float qq = q - k * 0.07f;
            if (qq < 0) continue;
            lay(layer, dot_for(3.0f - 0.6f * k), x, p->y + (p->vy - p->y) * ease_out(qq) + oy, COL(CREAM), 1 - 0.26f * k);
        }
        break;
    case K_STAR: {
        /* A twinkle: it springs open, breathes twice as it glows (bigger and smaller, brighter and
         * dimmer) and thins away, turning through its faces as it goes: glint, four points, eight
         * points, a soft diamond, and back out the same way. Two faces are laid over each other while one becomes the next. */
        static const uint8_t FACE[] = { 0, 1, 2, 3, 2, 1, 0 };
        const int steps = (int)(sizeof FACE / sizeof FACE[0]) - 1;
        float env = q < 0.18f ? ease_out_back(q / 0.18f) : 1 - ease_in((q - 0.18f) / 0.82f) * 0.9f;
        float beat = sinf((q * 2.5f + p->phase) * 2 * PI_F);
        float r = p->size * env * (1 + 0.22f * beat);
        float glow = (q > 0.85f ? (1 - q) / 0.15f : 1) * (0.78f + 0.22f * beat);
        if (r < STAR_MIN) { if (r >= 1) lay(layer, dot_for(r * 0.7f), x, y, COL(p->color), glow); break; }
        float at = q * steps;
        int i = (int)at;
        if (i >= steps) i = steps - 1;
        float mix = at - i;
        mix = mix * mix * (3 - 2 * mix);
        int ri = LV_MIN((int)lroundf(r), STAR_MAX) - STAR_MIN;
        if (FACE[i] == FACE[i + 1]) mix = 0;
        lay(layer, &star_spr[FACE[i]][ri], x, y, COL(p->color), glow * (1 - mix * mix));
        if (mix > 0.02f) lay(layer, &star_spr[FACE[i + 1]][ri], x, y, COL(p->color), glow * (1 - (1 - mix) * (1 - mix)));
        break;
    }
    default: break;
    }
}

static void glow_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    glow_t *g = lv_obj_get_user_data(obj);
    if (!g) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    /* the light at the back, the confetti in the middle, the sparkles in front */
    static const uint8_t ORDER[] = { K_BLOOM, K_RING, K_RAY, K_CONF, K_SPARK, K_ROCKET, K_STAR };
    for (size_t o = 0; o < sizeof ORDER; o++)
        for (int i = 0; i < SPARK_MAX; i++)
            if (g->pt[i].kind == ORDER[o]) draw_part(g, layer, &g->pt[i], (float)c.x1, (float)c.y1);
}

static void glow_tick(lv_timer_t *timer)
{
    glow_t *g = lv_timer_get_user_data(timer);
    g->t = (int32_t)lv_tick_elaps(g->born);
    bool busy = false, has = false;
    lv_area_t box = { 0, 0, 0, 0 };
    for (int i = 0; i < SPARK_MAX; i++) {
        part_t *p = &g->pt[i];
        if (p->kind == K_NONE) continue;
        float x, y, reach;
        if (g->t >= p->t0 + p->life) {
            if (p->loop && p->kind == K_STAR) star_start(p, g->t);
            else if (p->loop) rain_start(p, g->t, false);
            else { p->kind = K_NONE; continue; }
        }
        busy = true;
        if (!place(p, g->t, &x, &y, &reach)) continue;
        if (p->kind == K_CONF && !p->loop && y > SCREEN_H + 20) { p->kind = K_NONE; continue; }   /* fallen off the screen */
        lv_area_t a = { (int32_t)(x - reach) - 1, (int32_t)(y - reach) - 1, (int32_t)(x + reach) + 1, (int32_t)(y + reach) + 1 };
        if (!has) box = a;
        else {
            box.x1 = LV_MIN(box.x1, a.x1); box.y1 = LV_MIN(box.y1, a.y1);
            box.x2 = LV_MAX(box.x2, a.x2); box.y2 = LV_MAX(box.y2, a.y2);
        }
        has = true;
    }
    /* redraw the box of what was showing and of what is showing now */
    lv_area_t c, a;
    lv_obj_get_coords(g->obj, &c);
    if (g->has) { a = g->box; lv_area_move(&a, c.x1, c.y1); lv_obj_invalidate_area(g->obj, &a); }
    if (has) { a = box; lv_area_move(&a, c.x1, c.y1); lv_obj_invalidate_area(g->obj, &a); }
    g->box = box;
    g->has = has;
    if (!busy) lv_obj_delete(g->obj);   /* the last piece is gone (glow_gone ends the timer) */
}

static void glow_gone(lv_event_t *e)
{
    glow_t *g = lv_obj_get_user_data(lv_event_get_target(e));
    if (!g) return;
    lv_timer_delete(g->timer);
    lv_free(g->bloom.px);
    lv_free(g);
}

/* The parent's layer, on top of everything else in it. */
static glow_t *glow_for(lv_obj_t *parent)
{
    if (!parent) return NULL;
    uint32_t n = lv_obj_get_child_count(parent);
    for (uint32_t i = n; i-- > 0;) {
        lv_obj_t *o = lv_obj_get_child(parent, (int32_t)i);
        uint32_t ne = lv_obj_get_event_count(o);
        for (uint32_t k = 0; k < ne; k++) {
            if (lv_event_dsc_get_cb(lv_obj_get_event_dsc(o, k)) == glow_draw) {
                glow_t *g = lv_obj_get_user_data(o);
                if (!g->pinned) lv_obj_move_foreground(o);
                g->t = (int32_t)lv_tick_elaps(g->born);
                return g;
            }
        }
    }
    shapes_make();
    glow_t *g = lv_malloc_zeroed(sizeof(glow_t));
    if (!g) return NULL;
    lv_obj_t *o = ui_box(parent);
    lv_obj_add_flag(o, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    /* over the part of the parent that is showing (a list scrolled down: its screenful) */
    g->ox = lv_obj_get_scroll_x(parent);
    g->oy = lv_obj_get_scroll_y(parent);
    lv_obj_set_pos(o, g->ox, g->oy);
    lv_obj_set_size(o, SCREEN_W, SCREEN_H);
    g->obj = o;
    g->born = lv_tick_get();
    lv_obj_set_user_data(o, g);
    lv_obj_add_event_cb(o, glow_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, glow_gone, LV_EVENT_DELETE, NULL);
    g->timer = lv_timer_create(glow_tick, SPARK_MS, g);
    return g;
}

/* ================================================================ the effects */
void fx_glow_bloom(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r, uint32_t color, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    if (!g || r < 8) return;
    if (!g->bloom.px) {
        /* brightest in the middle, nothing at the rim, no edge anywhere */
        int n = 2 * r + 1;
        if (!sprite_alloc(&g->bloom, n, n)) return;
        g->bloom_r = r;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            float dx = (float)(x - r), dy = (float)(y - r), d2 = (dx * dx + dy * dy) / ((float)r * r);
            if (d2 < 1) { float f = 1 - d2; g->bloom.px[y * n + x] = (uint8_t)(255 * f * f); }
        }
    }
    part_t *p = part(g, K_BLOOM, delay_ms);
    if (!p) return;
    p->x = (float)(cx - g->ox);
    p->y = (float)(cy - g->oy);
    p->size = (float)g->bloom_r;
    p->color = color ? color : CREAM;
    p->life = 520;
}

void fx_glow_ring(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint32_t color, uint32_t ms, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    part_t *p = g ? part(g, K_RING, delay_ms) : NULL;
    if (!p) return;
    p->x = (float)(cx - g->ox);
    p->y = (float)(cy - g->oy);
    p->vx = (float)r0;
    p->vy = (float)r1;
    p->size = LV_CLAMP(3, (r1 - r0) / 40 + 2, 5);   /* a wide one starts a little thicker */
    p->color = color ? color : CREAM;
    p->life = (int32_t)(ms ? ms : 600);
}

void fx_glow_rays(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, int n, uint32_t color, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    if (!g || n <= 0) return;
    if (n > 24) n = 24;
    for (int i = 0; i < n; i++) {
        part_t *p = part(g, K_RAY, delay_ms);
        if (!p) return;
        p->x = (float)(cx - g->ox);
        p->y = (float)(cy - g->oy);
        p->rot = (uint8_t)((18 + i * 24 / n) % 24);   /* the first one straight up */
        p->shape = i & 1;                              /* every other one shorter, and not as far */
        p->vx = (float)r0;
        p->vy = (float)r0 + (float)(r1 - r0) * (p->shape ? 0.72f : 1.0f);
        p->color = color ? color : FX_BRAND[(i * 3) % 7];
        p->life = p->shape ? 420 : 520;
    }
}

static void throw_pieces(glow_t *g, float cx, float cy, int n, float speed, uint32_t color, uint32_t delay, float a0, float spread, bool dots)
{
    for (int i = 0; i < n; i++) {
        part_t *p = part(g, K_CONF, delay + rnd(70));
        if (!p) return;
        /* evenly round (so it opens like a flower), each a little off its place */
        float a = spread >= PI_F ? (i + frand() * 0.8f) * 2 * PI_F / n : a0 + (frand() * 2 - 1) * spread;
        float v = speed * (0.45f + 0.55f * frand());
        p->x = cx + (dots ? 0 : 16 * cosf(a));
        p->y = cy + (dots ? 0 : 16 * sinf(a));
        p->vx = v * cosf(a);
        p->vy = v * sinf(a) - (dots ? 0 : speed * 0.3f);
        p->g = dots ? 380 : 640;
        p->k = dots ? 2.6f : 2.3f;
        p->shape = dots ? 0 : frand() < 0.58f;
        p->size = dots ? 1.5f + frand() * 1.5f : 2.5f + frand() * 1.5f;
        p->phase = frand() * 6.28f;
        p->spin = (frand() < 0.5f ? -1 : 1) * (5 + frand() * 9);
        p->flip = 5 + frand() * 8;
        p->color = color ? color : party();
        p->life = dots ? 450 + (int32_t)rnd(350) : 1100 + (int32_t)rnd(900);
    }
}

void fx_glow_shoot(lv_obj_t *parent, int32_t cx, int32_t cy, int n, int32_t speed, uint32_t color, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    if (g) throw_pieces(g, (float)(cx - g->ox), (float)(cy - g->oy), n, (float)speed, color, delay_ms, 0, PI_F, false);
}

void fx_glow_spray(lv_obj_t *parent, int32_t cx, int32_t cy, int n, int32_t angle_deg, int32_t spread_deg, int32_t speed, uint32_t color)
{
    glow_t *g = glow_for(parent);
    if (g) throw_pieces(g, (float)(cx - g->ox), (float)(cy - g->oy), n, (float)speed, color, 0, angle_deg * PI_F / 180, spread_deg * PI_F / 180, true);
}

void fx_glow_sparkle(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    part_t *p = g ? part(g, K_STAR, delay_ms) : NULL;
    if (!p) return;
    p->x = (float)(cx - g->ox);
    p->y = (float)(cy - g->oy);
    p->size = 7 + frand() * 6;
    p->phase = frand();
    p->color = color ? color : party();
    p->life = 1250;
}

void fx_glow_sparkles(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color, uint32_t ms)
{
    for (int i = 0; i < n; i++) {
        float a = frand() * 2 * PI_F, d = (float)radius * (0.5f + 0.5f * frand());
        fx_glow_sparkle(parent, cx + (int32_t)(d * cosf(a)), cy + (int32_t)(d * sinf(a)), color, ms ? rnd(ms) : 0);
    }
}

void fx_glow_twinkle(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color)
{
    glow_t *g = glow_for(parent);
    for (int i = 0; g && i < n; i++) {
        part_t *p = part(g, K_STAR, 0);
        if (!p) return;
        p->vx = (float)(cx - g->ox);
        p->vy = (float)(cy - g->oy);
        p->g = (float)radius;
        p->color = color ? color : party();
        p->life = 1400;
        p->loop = 1;
        star_start(p, g->t);
    }
}

void fx_glow_under(lv_obj_t *parent, lv_obj_t *front)
{
    glow_t *g = glow_for(parent);
    if (!g || !front || lv_obj_get_parent(front) != parent) return;
    g->pinned = true;
    int32_t at = lv_obj_get_index(front), me = lv_obj_get_index(g->obj);
    lv_obj_move_to_index(g->obj, me < at ? at - 1 : at);
}

void fx_glow_firework(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    if (!g) return;
    const uint32_t climb = 380;
    float x = (float)(cx - g->ox), y = (float)(cy - g->oy);
    part_t *p = part(g, K_ROCKET, delay_ms);
    if (!p) return;
    p->x = x;
    p->y = 440;        /* it rises from here */
    p->vy = y;
    p->life = (int32_t)climb;
    uint32_t c = color ? color : party(), at = delay_ms + climb;
    /* it opens: a round of sparks, a smaller round inside, a ring and a sparkle where it burst */
    for (int i = 0; i < 24; i++) {
        bool inner = i >= 16;
        if (!(p = part(g, K_SPARK, at))) return;
        float a = (i + (inner ? 0.5f : 0)) * 2 * PI_F / (inner ? 8 : 16), v = inner ? 120 : 235 + frand() * 25;
        p->x = x;
        p->y = y;
        p->vx = v * cosf(a);
        p->vy = v * sinf(a);
        p->g = 170;
        p->k = 2.7f;
        p->size = inner ? 2.0f : 2.5f;
        p->phase = frand() * 6.28f;
        p->color = inner ? CREAM : c;
        p->life = inner ? 700 : 950 + (int32_t)rnd(250);
    }
    if ((p = part(g, K_STAR, at))) { p->x = x; p->y = y; p->size = 15; p->color = CREAM; p->life = 420; }
}

void fx_glow_rain(lv_obj_t *parent, uint32_t color, uint32_t ms, uint32_t delay_ms)
{
    glow_t *g = glow_for(parent);
    if (!g) return;
    /* for ms: a dozen a second, each falling once. ms 0: sixteen that keep coming round until the parent goes */
    int n = ms ? LV_CLAMP(6, (int)(ms * 12 / 1000), 40) : 16;
    for (int i = 0; i < n; i++) {
        part_t *p = part(g, K_CONF, 0);
        if (!p) return;
        rain_start(p, g->t, true);
        p->color = color ? color : party();
        p->loop = ms == 0;
        p->t0 = g->t + (int32_t)delay_ms + (int32_t)(ms ? rnd(ms) : rnd(4200));
    }
}
