/*
 * Motion for the Circle screens, after artifacts/reward-burst/index.html (the Reward Unlocked
 * mock): a charge, a burst with a flash, dot shockwaves, rays and confetti, Biscuit springing
 * out of his window, halo rings that spring into place and twinkle, words that pop in, and a
 * party loop with sparks from his paws and a drizzle of confetti.
 *
 * Everything is LVGL animations and a few custom-drawn objects; translate and opacity cost
 * nothing extra (LVGL 9 applies opa to children), scale only on small things. Pieces delete
 * themselves. A timeline is a handful of fx_at() calls that die with their owner.
 */
#pragma once
#include "lvgl.h"
#include <stdint.h>
#include <stdbool.h>

/* confetti colours (the mock's palette: lime, salmon, lavender, mint, sky, bone) */
/* The brand's friends, mixed at random into every dot, star and confetti piece: lavender, mint,
 * bubblegum, coral, sky, carrot, amber. FX_PARTY and FX_STARS are the same mix (kept for callers). */
extern const uint32_t FX_BRAND[7];
extern const uint32_t FX_PARTY[6];
extern const uint32_t FX_STARS[4];

/* ---- timeline ---- */
typedef void (*fx_cb_t)(lv_obj_t *owner, void *user);
/* Call fn after ms, unless owner is deleted first. */
void fx_at(lv_obj_t *owner, uint32_t ms, fx_cb_t fn, void *user);

/* ---- confetti (the spark layer's pieces: smooth dots and paper strips in the brand's mix) ---- */
/* n pieces fly out of (cx, cy) in parent, slow in the air, tumble, fall and fade. spread scales
 * how far they go (300 = right across the screen). colors is not used any more. */
void fx_confetti(lv_obj_t *parent, int32_t cx, int32_t cy, int n, const uint32_t *colors, int ncolors, int32_t spread);
/* Little sparks from a paw: side -1 flies left, +1 right. */
void fx_sparks(lv_obj_t *parent, int32_t x, int32_t y, int side);
/* A light drizzle of confetti from the top for ms (0 = until parent goes). */
void fx_drizzle(lv_obj_t *parent, uint32_t ms, const uint32_t *colors, int ncolors);

/* ---- the burst: a bloom of light, rings opening one after another, rays; before it, if asked,
 * the charge (its own little object, gone at the burst) ---- */
typedef struct {
    bool charge;         /* 24 dots light up round the centre before the burst, then squeeze in */
    uint32_t burst_at;   /* ms after creation */
    int32_t flash_r;     /* the bloom's reach in px (0 = none) */
    int waves;           /* rings, up to 3 */
    int32_t wave_r0;     /* where the rings start (0 = 44) */
    int32_t wave_span;   /* how far they open (0 = 190) */
    bool rays;           /* 24 dashes leaping out */
} fx_burst_cfg_t;
lv_obj_t *fx_burst_create(lv_obj_t *parent, int32_t cx, int32_t cy, const fx_burst_cfg_t *cfg);

/* ---- entrances ---- */
void fx_rise(lv_obj_t *obj, int32_t dy, uint32_t delay_ms);           /* up from dy lower while fading in */
void fx_rise_children(lv_obj_t *parent, int32_t dy, uint32_t stagger_ms);
void fx_slide(lv_obj_t *obj, int32_t dy, uint32_t delay_ms);          /* like rise, no fade */
void fx_spring(lv_obj_t *obj, uint32_t delay_ms);                     /* scale from 40 % with a spring, fading in (small things) */
void fx_spring_children(lv_obj_t *parent, uint32_t stagger_ms);
void fx_pop(lv_obj_t *obj, uint32_t delay_ms);                        /* a quick grow from 60 % */
void fx_bounce(lv_obj_t *obj, int32_t height, uint32_t delay_ms);     /* a hop up and back */
void fx_jolt(lv_obj_t *obj, int32_t amp, uint32_t ms, uint32_t delay_ms);   /* the whole screen shaken by the burst */
/* The words of text pop in one after another (the mock's title), centred at y. */
void fx_words(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int32_t y, uint32_t delay_ms, uint32_t stagger_ms);
/* An image flies from one centre to another while it scales (image scale units: 256 = 1x). */
void fx_fly(lv_obj_t *img, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t scale0, int32_t scale1, uint32_t ms, uint32_t delay_ms, bool twirl);
/* Biscuit's window switches on from the centre outwards (the pet is put back as it was after). */
void fx_iris(lv_obj_t *pet, uint32_t ms, uint32_t delay_ms);

/* ---- sparks (glow.c): the celebration's graphics, smooth shapes laid down in their colour. All
 * of a parent's share one layer on top of it, gone when the last piece is. color 0 = the brand's
 * mix (a ring or a bloom: cream). ---- */
/* A breath of light, r px out from the centre, gone in half a second. */
void fx_glow_bloom(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r, uint32_t color, uint32_t delay_ms);
/* A thin circle that opens from r0 to r1, slowing and thinning away. */
void fx_glow_ring(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint32_t color, uint32_t ms, uint32_t delay_ms);
/* n dashes (8, 12 or 24) leap out from r0 to r1, every other one shorter, and shrink to dots. */
void fx_glow_rays(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, int n, uint32_t color, uint32_t delay_ms);
/* A sparkle: a four-point star that swells, settles and shrinks. And n of them scattered over ms. */
void fx_glow_sparkle(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms);
void fx_glow_sparkles(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color, uint32_t ms);
/* Confetti: n pieces thrown out of a point (speed px/s), slowed by the air, tumbling down. */
void fx_glow_shoot(lv_obj_t *parent, int32_t cx, int32_t cy, int n, int32_t speed, uint32_t color, uint32_t delay_ms);
/* n small dots thrown one way (angle -90 = up, give or take spread). */
void fx_glow_spray(lv_obj_t *parent, int32_t cx, int32_t cy, int n, int32_t angle_deg, int32_t spread_deg, int32_t speed, uint32_t color);
/* A firework: a point climbs from the foot of the screen to (cx, cy) and opens. */
void fx_glow_firework(lv_obj_t *parent, int32_t cx, int32_t cy, uint32_t color, uint32_t delay_ms);
/* n sparkles that keep coming, each time somewhere new within radius, until the parent goes. */
void fx_glow_twinkle(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color);
/* The parent's sparks go just under `front` (one of its children) instead of on top of
 * everything: the header, the hill and the buttons stay clean. Call it before the effects. */
void fx_glow_under(lv_obj_t *parent, lv_obj_t *front);
/* Confetti drifts down from the top for ms (0 = until the parent goes). */
void fx_glow_rain(lv_obj_t *parent, uint32_t color, uint32_t ms, uint32_t delay_ms);

/* ---- small touches ---- */
void fx_ripple(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint32_t color);
void fx_ripple_from(lv_obj_t *around, int32_t r0, int32_t r1, uint32_t color);
/* The pop round something just ticked (r: its own radius): a ring and eight short rays. */
void fx_tick_pop(lv_obj_t *around, int32_t r, uint32_t color);
void fx_twinkle(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t radius, int n, uint32_t color, uint32_t ms);
void fx_count(lv_obj_t *label, int from, int to, const char *fmt, uint32_t ms);
