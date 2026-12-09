/*
 * The MyToki child app: entry points a platform calls. See hal.h for what the platform provides.
 * All of these run on the LVGL thread (on the board: with the display lock held).
 */
#pragma once
#include <stddef.h>

/* Build the screen and ask for today's plan. Call once, after LVGL, the display and touch exist. */
void mytoki_start(void);

/* Two hardware buttons (user, 2026-12-02): Home at 1 o'clock, check at 11 o'clock.
 * The check button (11 o'clock, where the lime cue lights): "I did it". It ticks a
 * step, finishes or starts a task, says I'm up, ticks the chore on the line, answers "Press to go on".
 * It never leaves a screen. */
void mytoki_button(void);
/* The button (either one) came up again: a task is finished by holding it, so the app must know. */
void mytoki_button_up(void);
/* The Home button (1 o'clock): back to the Home screen from anywhere (another page, a sheet, a
 * message, Playtime, a game). It never ticks anything and never stops the alarm. */
void mytoki_button_home(void);
/* A handheld with one button only (a test board with no check button fitted): that button does both
 * jobs, as it did before there were two: Home when away from Home, check on Home. */
void mytoki_button_single(void);
/* Free time: show the wheel on Home (Playtime's Spin button). */
void mytoki_show_wheel(void);

/* One accelerometer sample in g, 50 to 100 Hz (see app/motion.h for the device frame).
 * A platform without a sensor never calls it; the games then keep to touch. */
void mytoki_motion(float ax, float ay, float az);

/* Today's day plan arrived (JSON, device/docs/day-plan.md). The text is copied. */
void mytoki_day_received(const char *json, size_t len);

/* The day plan the platform kept from before a restart, while the server can't be reached: taken
 * only if it is today's and no day has arrived yet. The text is copied. */
void mytoki_day_cached(const char *json, size_t len);

/* The plan could not be fetched. reason: 0 = no network, 3 = not paired yet (the device shows its
 * pairing code), otherwise a server or parse error. */
void mytoki_day_failed(int reason);

/* Developer hooks used by the simulator's panel ("crash", "approved", "star", ...). */
void mytoki_debug(const char *command);
