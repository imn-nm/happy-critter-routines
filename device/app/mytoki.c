/*
 * The MyToki child app: owns today's plan and the child's progress, works out which screen
 * applies every quarter second, and turns taps and the two buttons into actions.
 * Runs unchanged in the simulator and on the ESP32-S3 board.
 */
#include "mytoki.h"
#include "hal.h"
#include "day.h"
#include "logic.h"
#include "cJSON.h"
#include "pet/pet.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "ui/home.h"
#include "ui/fx.h"
#include "ui/pages.h"
#include "ui/overlays.h"
#include "ui/wheel.h"
#include "ui/swipe.h"
#include "ui/controls.h"
#include "play/play.h"
#include "play/games.h"
#include "motion.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TICK_MS 250
#define REFRESH_MS (30 * 1000)     /* a parent's change (a new time, a task marked done) shows within this */
#define REFRESH_MAX_MS (5 * 60 * 1000)   /* while the server fails, each look waits twice as long, up to this */
#define OFFLINE_RETRY_MS 15000
#define OFFLINE_RETRY_MAX_MS (2 * 60 * 1000)   /* the same with no day yet ("Getting your day ready") */
#define DONE_HOLD_MS 3000
#define DONE_OFFER_MS 5000         /* done early: "Press for Homework" while the ring at the button shrinks */
#define SAY_MS 7000
#define STEPS_ALL_MS 2500         /* the last step checked: the list stays a moment before the room comes back */
#define AUTO_NEXT_MS STEPS_ALL_MS /* a whole-task checklist done: then the next thing starts (an untick in that time stops it) */
#define STEPS_PEEK_MS 8000        /* "Steps done" tapped: the list again, to uncheck one */
#define SLEEP_MS 10000            /* put down this long (and not touched), the screen goes off */
#define IDLE_MS (2 * 60 * 1000)   /* moving but no touch or button this long (a pocket, a bag): off too... */
#define GLANCE_MS 30000           /* ...or this long after a pickup lit it, if it's still not touched */
#define GAME_IDLE_MS (5 * 60 * 1000)   /* in a game: the tilt games are played without a touch */
#define DIM_AFTER_MS 15000        /* untouched this long, the panel eases down to 70% */
#define DARK_TICK_MS 1000         /* the app's tick while the screen is dark (TICK_MS while it's on) */
#define SYNC_GRACE_S 120          /* what the child did here wins over a fresh plan this long (the server may not have it yet); then the plan, where a grown-up may have changed it, wins */
#define PET_VIEW_MS 6000            /* the spin's result stays this long, then Biscuit plays it */
#define GET_READY_S (5 * 60)
#define WHEEL_MIN_S (10 * 60)
#define IDLE_HOME_MS 45000
#define ALARM_LOOP_MS 2000         /* the alarm's phrase again every 2 s while it rings (user, 2026-10-22: a loop, not a chirp every half minute)... */
#define ALARM_SOFT_MS 20000        /* ...quiet for the first 20 s, a little louder for the next 20, then full... */
#define ALARM_RING_S (30 * 60)     /* ...for half an hour after wake-up at most (user, 2026-12-09), until the button: by the
                                    * clock, so a MyToki that was flat or off in the morning doesn't ring when it comes back.
                                    * Quiet after that, it still waits for the button: the morning starts when the child does */
#define PING_FOR_MS 30000          /* "Ring MyToki now" rings for half a minute at most */
#define SNOOZE_S (5 * 60)
#define MAX_SNOOZES 2
#define SCHOOL_OFF_S (3 * 60)      /* "Off to school!" for the first three minutes of School */
#define WELCOME_S (3 * 60)         /* "Welcome home!" for three minutes after School */
#define BED_SOON_S (10 * 60)       /* "Bedtime soon" ten minutes before the routine */
#define HELLO_MS 1800              /* "Hi, Amira!" after pairing */

typedef enum {
    ST_NONE, ST_SLEEPY, ST_ALARM, ST_SNOOZE, ST_IM_UP, ST_TASK, ST_DONE, ST_EVENT_PREP, ST_EVENT_READY,
    ST_EVENT, ST_SCHOOL_OFF, ST_SCHOOL, ST_WELCOME, ST_FREE, ST_WAITING, ST_WAIT_START, ST_BED_SOON, ST_BEDTIME,
    ST_DAY_OVER, ST_ALL_DONE, ST_FREE_DAY, ST_REST,
} state_t;

static struct {
    day_plan_t *plan;
    bool have_plan;
    char today[11];
    hal_time_t t;
    int32_t now_s;
    logic_now_t now;
    state_t state;
    int focus;
    uint16_t ticks[DAY_MAX_TASKS];   /* the steps checked, in any order: bit i = step i */
    int steps_peek;                  /* the task whose checked list shows again, or -1 */
    int auto_next;                   /* a whole-task checklist just finished: the task that moves on by itself, or -1 */
    uint32_t auto_next_at;
    int32_t chore_at[DAY_MAX_CHORES]; /* when the child last checked or unchecked each chore here (s of the day), or -1 */
    char gift_seen[40];               /* the last grown-up's free time greeted */
    char test_seen[24];               /* the last "Ring MyToki now" seen (kept: "alarm_test") */
    char volume_seen[24];             /* the last sound level a grown-up set that was applied (kept: "volume_set") */
    bool pinging;                     /* ringing for it: the alarm's sound over whatever is showing */
    uint32_t ping_ms, ping_next_ms;   /* when it began, when the phrase plays next */
    uint32_t steps_peek_until;
    int done_task;
    uint32_t done_until;
    int32_t done_press_s;   /* when the button finished it (the 3 s cheer comes after) */
    int done_saved;         /* minutes saved by finishing early */
    int done_next;          /* the task a press pulls forward during the cheer, or -1 */
    uint32_t done_hold;     /* how long the cheer lasts (ms) */
    int ready_task;
    uint32_t ready_until;
    char say[48], say_key[64];
    uint32_t say_until;
    int32_t free_window;
    int32_t play_until_s;       /* a free or rest day: when this hour of Playtime is up (s of the day) */
    bool free_pet_view, reminded;
    uint32_t pet_view_at;       /* after a spin: when the result gives way to Biscuit playing (0 = none) */
    pet_activity_t free_act;
    int last_current;
    state_t last_state;
    bool requested, fetching;
    uint32_t last_fetch, retry_at;
    uint32_t refresh_ms, retry_ms;   /* the waits now: longer while the server fails, back to the start once it answers */
    uint32_t plan_hash;         /* the last day received, to skip one that hasn't changed */
    int32_t reapply_until_s;    /* until then (s of the day) a day is laid over again even unchanged: something done here is in its grace */
    int32_t sync_hold_s;        /* until then what was done here stands: something has not reached the server, or only just has */
    bool rolled;                /* the plan is an older day's carried on as today's (roll_plan): the server has not sent today */
    lv_obj_t *carousel, *pg_rewards, *pg_home, *pg_chores;
    int swipe_from;            /* the page a sideways swipe started on */
    bool swipe_pending;        /* ...and it is about to turn the carousel */
    bool turning;              /* the carousel is moving under a finger or to its page: the pet holds still */
    bool gliding;              /* ...on a turn of our own (go_page), which lands in carousel_landed */
    bool pet_rest;             /* the pet is out of sight on Home (a list, a game, something over it) */
    int page;
    bool night_lock, rewards_only, fresh;
    char progress_date[11];
    /* the morning */
    bool alarm_ack, welcome_ack;
    uint8_t snoozes;
    int32_t snooze_until;       /* seconds of the day */
    uint32_t imup_until;        /* ms: the 3 s "You're up!" */
    int32_t up_s;               /* when the child got up today (I'm up, or the first thing done on Wake Up), s of the day; -1 not yet */
    uint32_t alarm_next_ms;     /* when the alarm's phrase plays next */
    uint32_t alarm_ring_ms;     /* when it began ringing (again, after a snooze) */
    int school_task;            /* today's School row, or -1 */
    /* the device */
    uint32_t hello_until;       /* ms: "Hi, Amira!" after pairing */
    int battery_shown;          /* the last low-battery step shown (10, 5), or 0 */
    uint8_t brightness;
    uint8_t user_bright, volume;   /* the child's choices in the pull-down: how much of the usual brightness, how loud */
    int32_t last_now_s;         /* to notice the clock jumping back (the simulator's jumps) */
    /* the screen off when put down */
    bool screen_off, sleep_test;
    bool idle_off;                  /* it went off untouched while moving: only the button or a touch wakes it */
    uint32_t pick_ms;               /* a pickup last lit it */
    uint32_t touch_ms, awake_ms;    /* the last touch or press; the screen last came on */
    int shift, shift_min;           /* burn-in: where the picture sits now (SHIFT), the minute it last moved */
    lv_timer_t *tick_timer;
    lv_obj_t *wake_catcher;         /* over everything while it's off: the touch that wakes it does nothing else */
} app;

static void screen_wake(void);
static void pixel_shift(bool now);
static void screen_init(void);

/* ---- a task's steps: checked in any order, and unchecked again ---- */
static uint16_t steps_mask(int f) { return (uint16_t)((1u << app.plan->tasks[f].nsteps) - 1); }
static bool steps_all(int f) { return app.plan->tasks[f].nsteps && (app.ticks[f] & steps_mask(f)) == steps_mask(f); }
/* The checklist is the whole task (Get dressed, Wake Up's Pee and Brush teeth, the bedtime routine):
 * ticking the last step finishes it and the next thing starts (user, 2026-10-22). Not for Must
 * finish (the day waits for Done), events and School (their steps get them ready to go) or fun time. */
static bool steps_whole_task(const day_task_t *t) { return !t->important && !t->event && !t->fun && t->system != SYS_SCHOOL; }
static int steps_first_left(int f)
{
    for (int i = 0; i < app.plan->tasks[f].nsteps; i++)
        if (!(app.ticks[f] & (1u << i))) return i;
    return -1;
}
/* What the button checks: the step on the checklist's line, or the first one left if that's checked. */
static int steps_for_button(int f)
{
    int i = home_steps_current();
    if (i < 0 || i >= app.plan->tasks[f].nsteps || (app.ticks[f] & (1u << i))) i = steps_first_left(f);
    return i;
}

static void tick(lv_timer_t *timer);
static void on_sched_chore(int i);

/* ================================================================ small helpers */
static uint32_t now_ms(void) { return lv_tick_get(); }

static void lower(char *dst, size_t n, const char *src)
{
    size_t i = 0;
    for (; src[i] && i < n - 1; i++) dst[i] = (char)tolower((unsigned char)src[i]);
    dst[i] = 0;
}

/* Whole word (or word prefix with `prefix`) in a lower-case name. */
static bool word(const char *name, const char *w, bool prefix)
{
    size_t n = strlen(w);
    for (const char *p = name; (p = strstr(p, w)); p++) {
        bool start = p == name || !isalnum((unsigned char)p[-1]);
        bool end = prefix || !isalnum((unsigned char)p[n]);
        if (start && end) return true;
    }
    return false;
}

static bool any(const char *name, const char *const *words, bool prefix)
{
    for (; *words; words++) if (word(name, *words, prefix)) return true;
    return false;
}

static const char *const SPORTS[] = { "soccer", "football", "sport", "sports", "gym", "gymnastics", "basketball", "baseball",
    "softball", "tennis", "hockey", "run", "running", "exercise", "workout", "pe", "p.e.", "karate", "judo", "taekwondo",
    "martial", "cycling", "bike", "biking", "cricket", "rugby", "volleyball", "lacrosse", "golf", "athletics", "track", NULL };
static const char *const SPORTS_PREFIX[] = { "swim", "jog", "skat", NULL };
static const char *const WIND_DOWN[] = { "bedtime routine", "ready for bed", "wind down", NULL };
static const char *const MEALS[] = { "breakfast", "lunch", "dinner", "snack", "eat", "meal", "supper", NULL };
static const char *const LEARN[] = { "school", "class", "lesson", "learn", "read", "book", "story", NULL };
static const char *const HANDS[] = { "wash hands", "wash your hands", "wash my hands", "wash the hands", "washing hands", "hand wash", "handwash", NULL };
static const char *const SHOWER[] = { "shower", "bath", "bathtime", "wash hair", NULL };
static const char *const TIDY[] = { "tidy", "clean up", "clean room", "clean your room", "clean my room", "pick up", "put away",
    "chore", "chores", "dishes", "laundry", "make bed", "make the bed", "make your bed", "make my bed", "sweep", "vacuum", NULL };
static const char *const DRESS[] = { "get dressed", "getting dressed", "clothes", "uniform", "pyjamas", "pajamas", "pjs", "socks",
    "shoes", "coat", "jacket", NULL };
static const char *const WAKE[] = { "get up", "getting up", "im up", "i'm up", "good morning", NULL };
static const char *const MUSIC[] = { "piano", "keyboard", "music", "instrument", "violin", "guitar", "recorder", "drum", "ukulele",
    "cello", "flute", "trumpet", NULL };
static const char *const HOOPS[] = { "basketball", "netball", "shoot hoops", "hoops", NULL };
static const char *const HOMEWORK[] = { "homework", "study", "worksheet", "spelling", "math", "maths", "write", "writing", "journal", NULL };
static const char *const ART[] = { "draw", "paint", "color", "colour", "craft", "art", NULL };
static const char *const OUT[] = { "outside", "outdoor", "park", "garden", "nature", NULL };
static const char *const GAME[] = { "game", "gaming", "play", "screen", "tv", "video", "tablet", NULL };

static bool is_sports(const char *n) { return any(n, SPORTS, false) || any(n, SPORTS_PREFIX, true); }
static bool is_sleep(const char *n) { return !strcmp(n, "bedtime") || word(n, "sleep", true) || word(n, "nap", false); }

/* spriteClips.ts activityForTask */
static pet_activity_t activity_for(const day_task_t *t)
{
    if (t->activity > 0) return (pet_activity_t)t->activity;
    char n[48];
    lower(n, sizeof n, t->title);
    for (const char *const *w = WIND_DOWN; *w; w++) if (strstr(n, *w)) return PET_ACT_READING;
    if (strstr(n, "brush") || strstr(n, "teeth") || strstr(n, "tooth")) return PET_ACT_BRUSHING;
    /* Before meals: "Wash hands before dinner", "Clean up after dinner". */
    for (const char *const *w = HANDS; *w; w++) if (strstr(n, *w)) return PET_ACT_HANDWASHING;
    if (any(n, SHOWER, false)) return PET_ACT_SHOWER;
    if (any(n, TIDY, true)) return PET_ACT_TIDYING;
    if (any(n, DRESS, false) || word(n, "dress", true)) return PET_ACT_DRESSING;
    if (any(n, WAKE, false) || word(n, "wake", true)) return PET_ACT_WAKING;
    for (const char *const *w = MEALS; *w; w++) if (strstr(n, *w)) return PET_ACT_EATING;
    /* Before sport and reading: "piano lesson", "basketball practice". */
    if (any(n, MUSIC, false)) return PET_ACT_MUSIC;
    if (any(n, HOOPS, false)) return PET_ACT_BASKETBALL;
    if (is_sports(n)) return PET_ACT_SPORTS;
    if (any(n, HOMEWORK, false)) return PET_ACT_HOMEWORK;
    for (const char *const *w = LEARN; *w; w++) if (strstr(n, *w)) return PET_ACT_READING;
    if (any(n, ART, false) || strstr(n, "colo")) return PET_ACT_DRAWING;
    if (strstr(n, "bubble")) return PET_ACT_BUBBLES;
    for (const char *const *w = OUT; *w; w++) if (strstr(n, *w)) return PET_ACT_OUTSIDE;
    if (any(n, GAME, false)) return PET_ACT_GAMING;
    if (is_sleep(n)) return PET_ACT_SLEEPING;
    return PET_ACT_NONE;
}

/* ChildInterface promptForTask, with the Field Kit's greeting */
static const char *prompt_for(const day_task_t *t, char *buf, size_t n)
{
    if (t->say[0]) return t->say;
    char k[48];
    lower(k, sizeof k, t->title);
    for (const char *const *w = WIND_DOWN; *w; w++) if (strstr(k, *w)) return "Let\xE2\x80\x99s get cozy for bed!";
    if (t->system == SYS_WAKE || strstr(k, "wake") || strstr(k, "morning")) {
        snprintf(buf, n, "Good morning, %s!", app.plan->child.name);
        return buf;
    }
    if (is_sports(k)) return "Let\xE2\x80\x99s get moving!";
    if (t->system == SYS_BREAKFAST) return "Mmm, breakfast!";
    if (t->system == SYS_LUNCH) return "Lunch time!";
    if (t->system == SYS_DINNER) return "Dinner time!";
    if (strstr(k, "school") || strstr(k, "class") || strstr(k, "lesson") || strstr(k, "learn")) return "Let\xE2\x80\x99s learn together!";
    for (const char *const *w = MEALS; *w; w++) if (strstr(k, *w)) return "Let\xE2\x80\x99s eat together!";
    if (strstr(k, "brush") || strstr(k, "teeth") || strstr(k, "tooth")) return "Brush, brush, brush!";
    if (strstr(k, "read") || strstr(k, "book") || strstr(k, "homework") || strstr(k, "study")) return "I\xE2\x80\x99ll do it with you!";
    return NULL;
}

static const char *free_prompt(pet_activity_t a)
{
    switch (a) {
    case PET_ACT_READING: return "A little quiet time!";
    case PET_ACT_SPORTS: return "Let\xE2\x80\x99s get moving!";
    case PET_ACT_DRAWING: return "Let\xE2\x80\x99s draw a picture!";
    case PET_ACT_BUBBLES: return "Bubbles!";
    case PET_ACT_OUTSIDE: return "Let\xE2\x80\x99s play outside!";
    default: return "Let\xE2\x80\x99s have some fun!";
    }
}

static void first_word(char *dst, size_t n, const char *title)
{
    size_t i = 0;
    for (; title[i] && title[i] != ' ' && i < n - 1; i++) dst[i] = title[i];
    dst[i] = 0;
}

/* A length for the child to read: "45 min" under an hour, then "2 hr" or "3 hr 47 min". */
static const char *hr_min(char *dst, size_t n, int minutes)
{
    if (minutes < 60) snprintf(dst, n, "%d min", minutes);
    else if (minutes % 60 == 0) snprintf(dst, n, "%d hr", minutes / 60);
    else snprintf(dst, n, "%d hr %d min", minutes / 60, minutes % 60);
    return dst;
}

static void say(const char *key, const char *text, uint32_t ms)
{
    if (!text) return;
    if (key && !strcmp(key, app.say_key)) return;
    if (key) snprintf(app.say_key, sizeof app.say_key, "%s", key);
    snprintf(app.say, sizeof app.say, "%s", text);
    app.say_until = now_ms() + ms;
}

static void send(const char *type, const char *key, const char *id, int extra)
{
    char json[200], at[8];
    snprintf(at, sizeof at, "%02d:%02d", app.t.hour, app.t.minute);
    snprintf(json, sizeof json, "{\"type\":\"%s\",\"%s\":\"%s\",\"child_id\":\"%s\",\"date\":\"%s\",\"at\":\"%s\",\"value\":%d}",
             type, key, id, app.plan->child.id, app.today, at, extra);
    hal_send(json);
}

/* ================================================================ progress kept on the device */
static void morning_up(void);
static void save_progress(void)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "date", app.plan->date);
    cJSON *done = cJSON_AddObjectToObject(root, "done");
    cJSON *steps = cJSON_AddObjectToObject(root, "ticks");
    for (int i = 0; i < app.plan->ntasks; i++) {
        const day_task_t *t = &app.plan->tasks[i];
        if (t->done_at >= 0) cJSON_AddNumberToObject(done, t->id, t->done_at);
        if (app.ticks[i]) cJSON_AddNumberToObject(steps, t->id, app.ticks[i]);
    }
    /* chores checked or unchecked here: done or not, and when */
    cJSON *chores = cJSON_AddObjectToObject(root, "chores");
    for (int i = 0; i < app.plan->nchores; i++) {
        if (app.chore_at[i] < 0) continue;
        cJSON *c = cJSON_AddObjectToObject(chores, app.plan->chores[i].id);
        cJSON_AddBoolToObject(c, "done", app.plan->chores[i].done);
        cJSON_AddNumberToObject(c, "at", app.chore_at[i]);
    }
    cJSON *asked = cJSON_AddArrayToObject(root, "asked");
    for (int i = 0; i < app.plan->nrewards; i++)
        if (app.plan->rewards[i].state == REWARD_WAITING) cJSON_AddItemToArray(asked, cJSON_CreateString(app.plan->rewards[i].id));
    cJSON_AddBoolToObject(root, "alarm", app.alarm_ack);
    cJSON_AddNumberToObject(root, "snoozes", app.snoozes);
    if (app.up_s >= 0) cJSON_AddNumberToObject(root, "up", app.up_s);
    cJSON_AddBoolToObject(root, "welcome", app.welcome_ack);
    char *s = cJSON_PrintUnformatted(root);
    if (s) { hal_store_set("progress", s); cJSON_free(s); }
    cJSON_Delete(root);
}

/* A step checked or unchecked: a tap on it does either, the button only checks. The last one
 * checked doesn't finish the task (the steps get Shower ready; then comes the shower): Biscuit cheers,
 * the list stays a moment, then "All done!" with the button lit, and one more press finishes it (the
 * time left becomes free time, or the next task starts early). At an event, all checked is "You're
 * ready!". */
static void set_step(int f, int i, bool on)
{
    if (f < 0 || i < 0 || i >= app.plan->tasks[f].nsteps) return;
    if (!!(app.ticks[f] & (1u << i)) == on) return;
    if (on) app.ticks[f] |= (uint16_t)(1u << i);
    else app.ticks[f] &= (uint16_t)~(1u << i);
    if (on && app.plan->tasks[f].system == SYS_WAKE) morning_up();
    save_progress();
    if (app.state == ST_EVENT_PREP && steps_all(f)) {
        app.ready_task = f;
        app.ready_until = now_ms() + DONE_HOLD_MS;
        hal_play(HAL_SOUND_DONE);
        return;
    }
    if (on && steps_all(f)) {
        app.steps_peek = f;
        app.steps_peek_until = now_ms() + STEPS_ALL_MS;
        if (steps_whole_task(&app.plan->tasks[f])) { app.auto_next = f; app.auto_next_at = now_ms() + AUTO_NEXT_MS; }
    }
    if (!on && app.auto_next == f) app.auto_next = -1;   /* unticked in time: it stays */
    hal_play(HAL_SOUND_TICK);
    if (on) pet_react(home_pet(), steps_all(f) ? PET_CLIP_CELEBRATE : PET_CLIP_ENCOURAGE);
}

/* What the child did on this device today, laid over a fresh plan. A task done or a chore checked or
 * unchecked here counts only for SYNC_GRACE_S (the server may not have heard yet); after that the
 * plan says, so a grown-up undoing it in the app undoes it here too. Steps are only kept here.
 * While anything is still waiting to be sent (hal_unsent), and SYNC_GRACE_S after, it all stands:
 * the server cannot have it, so its plan must not undo it (a server that took the plan but not the
 * events turned finished tasks back to "not done" after two minutes; audit, 2026-12-17). The same on
 * a day the server has not sent at all (app.rolled). */
static void apply_progress(day_plan_t *p, int32_t now_s)
{
    const bool hold = app.rolled || hal_unsent() > 0 || now_s < app.sync_hold_s;
    memset(app.ticks, 0, sizeof app.ticks);
    for (int i = 0; i < DAY_MAX_CHORES; i++) app.chore_at[i] = -1;
    app.steps_peek = -1;
    app.auto_next = -1;
    app.alarm_ack = app.welcome_ack = false;
    app.snoozes = 0;
    app.snooze_until = 0;
    app.up_s = -1;
    static char buf[4096];
    if (!hal_store_get("progress", buf, sizeof buf)) return;
    cJSON *root = cJSON_Parse(buf);
    if (!root) return;
    const cJSON *date = cJSON_GetObjectItem(root, "date");
    if (cJSON_IsString(date) && !strcmp(date->valuestring, p->date)) {
        const cJSON *it;
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "done")) {
            int i = day_task_index(p, it->string);
            int32_t at = (int32_t)it->valuedouble;
            if (i >= 0 && p->tasks[i].done_at < 0 && (hold || now_s - at < SYNC_GRACE_S)) p->tasks[i].done_at = at;
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "steps")) {   /* (older: how many, in order) */
            int i = day_task_index(p, it->string), k = (int)it->valuedouble;
            if (i >= 0 && k > 0) app.ticks[i] = (uint16_t)((1u << LV_MIN(k, 16)) - 1);
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "ticks")) {
            int i = day_task_index(p, it->string);
            if (i >= 0) app.ticks[i] = (uint16_t)it->valuedouble;
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "chores")) {   /* (an older list of ids: past its grace) */
            const cJSON *at = cJSON_GetObjectItem(it, "at");
            if (!it->string || !cJSON_IsNumber(at)) continue;
            for (int i = 0; i < p->nchores; i++) {
                if (strcmp(p->chores[i].id, it->string)) continue;
                app.chore_at[i] = (int32_t)at->valuedouble;
                if (hold || now_s - app.chore_at[i] < SYNC_GRACE_S) p->chores[i].done = cJSON_IsTrue(cJSON_GetObjectItem(it, "done"));
            }
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(root, "asked"))
            for (int i = 0; i < p->nrewards; i++)
                if (cJSON_IsString(it) && !strcmp(p->rewards[i].id, it->valuestring) && p->rewards[i].state == REWARD_NONE) p->rewards[i].state = REWARD_WAITING;
        app.alarm_ack = cJSON_IsTrue(cJSON_GetObjectItem(root, "alarm"));
        app.welcome_ack = cJSON_IsTrue(cJSON_GetObjectItem(root, "welcome"));
        const cJSON *sn = cJSON_GetObjectItem(root, "snoozes");
        if (cJSON_IsNumber(sn)) app.snoozes = (uint8_t)sn->valuedouble;
        /* when the child got up: a plan that knows already has the morning laid out from then; one
         * that doesn't yet (or a server that never heard) gets it laid out here */
        const cJSON *up = cJSON_GetObjectItem(root, "up");
        int w = logic_morning_wake(p, NULL);
        if (w >= 0 && p->tasks[w].started_at >= 0) app.up_s = p->tasks[w].started_at;
        else if (w >= 0 && cJSON_IsNumber(up)) {
            app.up_s = (int32_t)up->valuedouble;
            p->tasks[w].started_at = app.up_s;
            logic_morning(p, app.up_s / 60);
        }
    }
    cJSON_Delete(root);
}

/* A grown-up's note (why stars came, why a reward was a no) is shown once: the ids of the ones
 * shown are kept here (store "notes"), and the server hears "note_seen" so it stops sending it. */
static bool note_known(const cJSON *notes, const char *id)
{
    const cJSON *it;
    cJSON_ArrayForEach(it, notes) if (cJSON_IsString(it) && !strcmp(it->valuestring, id)) return true;
    return false;
}

static void note_shown(cJSON *notes, const char *id, bool tell)
{
    cJSON_AddItemToArray(notes, cJSON_CreateString(id));
    while (cJSON_GetArraySize(notes) > 12) cJSON_DeleteItemFromArray(notes, 0);
    if (tell) send("note_seen", "note_id", id, 0);
}

/* Celebrations the child has already seen (approved rewards, streak stars). */
static void check_news(const day_plan_t *p)
{
    static char nbuf[640];
    cJSON *notes = hal_store_get("notes", nbuf, sizeof nbuf) ? cJSON_Parse(nbuf) : NULL;
    if (!cJSON_IsArray(notes)) { cJSON_Delete(notes); notes = cJSON_CreateArray(); }
    static char buf[1024];
    cJSON *seen = hal_store_get("seen", buf, sizeof buf) ? cJSON_Parse(buf) : NULL;
    bool first = !seen;
    if (!seen) seen = cJSON_CreateObject();
    cJSON *ap = cJSON_GetObjectItem(seen, "approved");
    if (!ap) ap = cJSON_AddArrayToObject(seen, "approved");
    cJSON *st = cJSON_GetObjectItem(seen, "streak");
    if (!st) st = cJSON_AddObjectToObject(seen, "streak");
    cJSON *dn = cJSON_GetObjectItem(seen, "denied");
    if (!dn) dn = cJSON_AddArrayToObject(seen, "denied");
    bool shown = false;
    extern void mytoki_open_rewards(int);
    /* a grown-up said no (or later) */
    for (int i = 0; i < p->nrewards; i++) {
        if (p->rewards[i].state == REWARD_WAITING) {
            /* asked again: the next no is news again */
            for (int k = cJSON_GetArraySize(dn) - 1; k >= 0; k--) {
                const cJSON *it = cJSON_GetArrayItem(dn, k);
                if (cJSON_IsString(it) && !strcmp(it->valuestring, p->rewards[i].id)) cJSON_DeleteItemFromArray(dn, k);
            }
            continue;
        }
        if (p->rewards[i].state != REWARD_DENIED) continue;
        bool known = false;
        const cJSON *it;
        cJSON_ArrayForEach(it, dn) if (cJSON_IsString(it) && !strcmp(it->valuestring, p->rewards[i].id)) known = true;
        const char *nid = p->rewards[i].note_id;
        bool new_note = nid[0] && !note_known(notes, nid);
        if (known) {
            /* the reason came after the no: into the screen if it is still up, else the screen again */
            if (!new_note) continue;
            if (first) { note_shown(notes, nid, false); continue; }
            if (denied_set_note(p->rewards[i].id, p->rewards[i].note)) { note_shown(notes, nid, true); continue; }
            if (shown) continue;
            denied_open(&p->rewards[i], p->rewards[i].note, mytoki_open_rewards);
            note_shown(notes, nid, true);
            shown = true;
            continue;
        }
        cJSON_AddItemToArray(dn, cJSON_CreateString(p->rewards[i].id));
        while (cJSON_GetArraySize(dn) > 24) cJSON_DeleteItemFromArray(dn, 0);
        if (first) { if (new_note) note_shown(notes, nid, false); continue; }
        if (!shown) {
            denied_open(&p->rewards[i], p->rewards[i].note, mytoki_open_rewards);
            if (new_note) note_shown(notes, nid, true);
            shown = true;
        }
    }
    /* stars from a grown-up: the balance went up */
    const cJSON *seen_stars = cJSON_GetObjectItem(seen, "stars");
    int before_stars = cJSON_IsNumber(seen_stars) ? (int)seen_stars->valuedouble : -1;
    const char *sid = p->child.star_note_id;
    bool new_star_note = sid[0] && !note_known(notes, sid);
    if (before_stars >= 0 && p->child.stars > before_stars && !shown) {
        stars_open(p->child.stars - before_stars, p->child.stars, new_star_note ? p->child.star_note : "");
        if (new_star_note) note_shown(notes, sid, true);
        shown = true;
    } else if (new_star_note && (first || before_stars < 0)) {
        note_shown(notes, sid, false);
    } else if (new_star_note) {
        /* the reason came after the stars: into "You got a star!" if it is still up, else that again */
        if (stars_set_note(p->child.star_note)) note_shown(notes, sid, true);
        else if (!shown) {
            int n = p->child.star_note_stars > 0 ? p->child.star_note_stars : 1;
            stars_open(n, p->child.stars, p->child.star_note);
            note_shown(notes, sid, true);
            shown = true;
        }
    }
    if (cJSON_IsNumber(seen_stars)) cJSON_SetNumberValue((cJSON *)seen_stars, p->child.stars);
    else cJSON_AddNumberToObject(seen, "stars", p->child.stars);
    for (int i = 0; i < p->nrewards; i++) {
        if (p->rewards[i].state != REWARD_APPROVED) continue;
        bool known = false;
        const cJSON *it;
        cJSON_ArrayForEach(it, ap) if (cJSON_IsString(it) && !strcmp(it->valuestring, p->rewards[i].id)) known = true;
        if (known) continue;
        cJSON_AddItemToArray(ap, cJSON_CreateString(p->rewards[i].id));
        while (cJSON_GetArraySize(ap) > 24) cJSON_DeleteItemFromArray(ap, 0);
        if (!first && !shown) { approved_open(&p->rewards[i], p->child.name, p->child.pet); shown = true; }
    }
    for (int i = 0; i < p->nstreaks; i++) {
        const day_streak_t *s = &p->streaks[i];
        const cJSON *was = cJSON_GetObjectItem(st, s->id);
        int before = cJSON_IsNumber(was) ? (int)was->valuedouble : -1;
        if (before != s->count) {
            if (cJSON_IsNumber(was)) cJSON_SetNumberValue((cJSON *)was, s->count);
            else cJSON_AddNumberToObject(st, s->id, s->count);
        }
        if (before >= 0 && s->count > before && !shown) {
            bool big = s->count >= s->goal;
            char line[64] = "";
            if (big) {
                int stars = p->child.stars;
                const day_reward_t *best = NULL, *near = NULL;
                for (int r = 0; r < p->nrewards; r++) {
                    const day_reward_t *rd = &p->rewards[r];
                    if (rd->state != REWARD_NONE && rd->state != REWARD_DENIED) continue;
                    if (rd->cost <= stars && (!best || rd->cost > best->cost)) best = rd;
                    if (rd->cost > stars && (!near || rd->cost < near->cost)) near = rd;
                }
                if (best) snprintf(line, sizeof line, "You can get %s!", best->title);
                else if (near) snprintf(line, sizeof line, "%d more for %s", near->cost - stars, near->title);
            }
            streak_open(s, big, line, mytoki_open_rewards, p->child.picture);
            shown = true;
        }
    }
    char *out = cJSON_PrintUnformatted(seen);
    if (out) { hal_store_set("seen", out); cJSON_free(out); }
    cJSON_Delete(seen);
    out = cJSON_PrintUnformatted(notes);
    if (out) { hal_store_set("notes", out); cJSON_free(out); }
    cJSON_Delete(notes);
}

/* Biscuit landed from a jump: little sparks from his paws, wherever he lives. */
static void on_land_sparks(lv_obj_t *pet, void *u)
{
    (void)u;
    int32_t lx, rx, y;
    pet_paws(pet, &lx, &rx, &y);
    lv_obj_t *par = lv_obj_get_parent(pet);
    fx_sparks(par, lx, y, -1);
    fx_sparks(par, rx, y, +1);
}

/* ================================================================ carousel */
/* The three round screens are stacked like a little pyramid: the one in front is full size on
 * top, the ones beside it sit lower, smaller and dimmer, each clipped to its circle. As the finger
 * drags, or the turn plays, every page is drawn by how far it is from the middle, so the leaving
 * page sinks back while the coming one rises into place. At rest a page is drawn plain (no
 * layer, no clipping): this costs only while something moves. */
#define DEPTH_SHRINK 0.22f   /* a page one screen away is 78 % */
#define DEPTH_DROP 36        /* ...and sits this much lower */
#define DEPTH_FADE 0.45f     /* ...at 55 % */

/* The drawer at the foot hears where the carousel is (on the board too). */
static void carousel_drawer(lv_event_t *e)
{
    (void)e;
    bool has_rewards = !lv_obj_has_flag(app.pg_rewards, LV_OBJ_FLAG_HIDDEN);
    drawer_set((float)lv_obj_get_scroll_x(app.carousel) / SCREEN_W - (has_rewards ? 1 : 0));
}

static void carousel_depth(lv_event_t *e)
{
    (void)e;
    if (!UI_DEPTH) return;
    int32_t sx = lv_obj_get_scroll_x(app.carousel);
    lv_obj_t *pages[3] = { app.pg_rewards, app.pg_home, app.pg_chores };
    int slot = 0;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *pg = pages[i];
        if (lv_obj_has_flag(pg, LV_OBJ_FLAG_HIDDEN)) continue;
        float t = (float)(slot * SCREEN_W - sx) / SCREEN_W;   /* 0 in the middle, 1 a screen to the right */
        slot++;
        float ad = fminf(fabsf(t), 1.0f);
        bool moving = ad > 0.002f;
        int32_t s = moving ? (int32_t)lroundf(256 * (1.0f - DEPTH_SHRINK * ad)) : 256;
        int32_t drop = moving ? (int32_t)lroundf(DEPTH_DROP * ad) : 0;
        lv_opa_t o = moving ? (lv_opa_t)lroundf(255 * (1.0f - DEPTH_FADE * ad)) : LV_OPA_COVER;
        if (lv_obj_get_style_transform_scale_x(pg, 0) != s) lv_obj_set_style_transform_scale(pg, s, 0);
        if (lv_obj_get_style_translate_y(pg, 0) != drop) lv_obj_set_style_translate_y(pg, drop, 0);
        if (lv_obj_get_style_opa_layered(pg, 0) != o) lv_obj_set_style_opa_layered(pg, o, 0);
        if (lv_obj_get_style_clip_corner(pg, 0) != moving) lv_obj_set_style_clip_corner(pg, moving, 0);
        float pt = moving ? t : 0.0f;
        if (pg == app.pg_home) home_parallax(pt);
        else if (pg == app.pg_rewards) rewards_page_parallax(pt);
        else chores_page_parallax(pt);
    }
}

/* The turn itself: our own animation (LVGL's snap is replaced), quick off the mark and soft to
 * land, its length by how far there is still to go. SCROLL_END is sent as it lands, as LVGL would. */
static void carousel_x(void *obj, int32_t v) { lv_obj_scroll_to_x(obj, v, LV_ANIM_OFF); }
static void carousel_landed(lv_anim_t *a) { app.gliding = false; lv_obj_send_event(a->var, LV_EVENT_SCROLL_END, NULL); }

static void go_page(int page, bool anim)
{
    lv_obj_t *target = page == 0 ? app.pg_rewards : page == 2 ? app.pg_chores : app.pg_home;
    if (lv_obj_has_flag(target, LV_OBJ_FLAG_HIDDEN)) page = 1;
    /* pages are a screen wide; hidden ones take no room */
    int slot = page - (page > 0 && lv_obj_has_flag(app.pg_rewards, LV_OBJ_FLAG_HIDDEN) ? 1 : 0);
    lv_obj_update_layout(app.carousel);
    lv_anim_delete(app.carousel, NULL);   /* LVGL's own throw or snap, or an earlier turn */
    int32_t from = lv_obj_get_scroll_x(app.carousel), to = slot * SCREEN_W;
    app.gliding = false;
    if (!anim || from == to) {
        lv_obj_scroll_to_x(app.carousel, to, LV_ANIM_OFF);
        app.page = page;
        app.turning = false;
        return;
    }
    app.gliding = true;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, app.carousel);
    lv_anim_set_exec_cb(&a, carousel_x);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, 220 + (uint32_t)(240 * labs(to - from) / SCREEN_W));
    lv_anim_set_path_cb(&a, ui_path_out);
    lv_anim_set_completed_cb(&a, carousel_landed);
    lv_anim_start(&a);
}

void mytoki_open_rewards(int unused)
{
    (void)unused;
    go_page(0, true);
}

/* Turning the carousel redraws the whole screen every frame, which is all the screen's link can
 * carry. The pet holds its frame for that half second, so every frame goes to the swipe. */
static void on_scrolling(lv_event_t *e)
{
    (void)e;
    if (app.turning) return;
    app.turning = true;
    pet_set_paused(home_pet(), true);
}

static void on_scroll_end(lv_event_t *e)
{
    (void)e;
    /* LVGL sends one as the finger lifts, before the snap has moved anywhere; when that lift was a
     * swipe, on_base_swipe decides the page and the settled one after its animation lands here */
    carousel_drawer(NULL);
    if (app.swipe_pending) return;
    int32_t x = lv_obj_get_scroll_x(app.carousel);
    int idx = (int)((x + SCREEN_W / 2) / SCREEN_W);
    bool has_rewards = !lv_obj_has_flag(app.pg_rewards, LV_OBJ_FLAG_HIDDEN);
    app.page = has_rewards ? idx : idx + 1;
    /* landed: the pet carries on from the frame it held, if Home is the page in view. (A turn of
     * our own moves the carousel a step at a time, and LVGL ends the scroll after every step: it
     * has landed only once the turn is over.) */
    app.turning = app.gliding;
    pet_set_paused(home_pet(), app.turning || app.page != 1 || app.pet_rest);
}

static bool can_lift_schedule(void);

/* A swipe on the day turns the carousel a page, even a short gentle one LVGL's snap would undo. */
static bool on_base_swipe(lv_obj_t *owner, int dir, lv_point_t start, void *user, bool commit)
{
    (void)owner; (void)start; (void)user;
    if (dir == SWIPE_DOWN) {
        /* the alarm: five more minutes, twice at most; nothing on screen says so (not a test ring) */
        if (app.state != ST_ALARM || app.snoozes >= MAX_SNOOZES) return false;
        if (commit) {
            app.snoozes++;
            app.snooze_until = app.now_s + SNOOZE_S;
            save_progress();
            tick(NULL);
        }
        return true;
    }
    if (dir == SWIPE_UP) {
        /* a flick up on Home lifts the day's schedule, like tapping the Next pill; a flick down puts it back */
        if (!can_lift_schedule()) return false;
        if (commit) schedule_open(app.plan, &app.now, app.now_s / 60, app.plan->child.picture, on_sched_chore);
        return true;
    }
    if (app.night_lock) return false;
    /* from the page the finger was on: finger to the left, the page on the right */
    int target = (commit ? app.swipe_from : app.page) - dir;
    if (target < 0 || target > 2) return false;
    if (target == 2 && app.rewards_only) return false;
    if (commit) {
        app.swipe_pending = false;
        app.page = target;
        go_page(target, true);
    } else {
        app.swipe_from = app.page;
        app.swipe_pending = true;
    }
    return true;
}

/* Whether a flick up on Home would lift the schedule right now (on_base_swipe says the same): only
 * from the hill at the bottom, where the schedule is, so a flick on the room or a list doesn't. */
#define PULL_Y 340
static bool can_lift_schedule(void)
{
    if (app.page != 1 || app.night_lock || !app.have_plan || !app.plan) return false;
    if (swipe_start().y < PULL_Y) return false;
    return app.state != ST_ALARM && app.state != ST_SNOOZE && app.state != ST_SLEEPY;
}

/* The day leans with the finger: dragged up on Home it lifts a little (the schedule is down
 * there), in the morning the alarm gives a little to a pull down (a snooze); let go and it
 * settles back, under the sheet if the flick landed. A finger that a list or the carousel has
 * taken is left alone. */
static bool leaning;
static void lean_y(void *obj, int32_t v) { lv_obj_set_style_translate_y(obj, v, 0); drawer_refresh(); }

static void on_base_drag(int32_t dx, int32_t dy, bool end)
{
    lv_obj_t *pg = app.pg_home;
    if (end) {
        if (!leaning) return;
        leaning = false;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, pg);
        lv_anim_set_exec_cb(&a, lean_y);
        lv_anim_set_values(&a, lv_obj_get_style_translate_y(pg, 0), 0);
        lv_anim_set_duration(&a, 320);
        lv_anim_set_path_cb(&a, ui_path_settle);
        lv_anim_start(&a);
        return;
    }
    if (app.page != 1 || play_is_open()) return;
    lv_indev_t *in = lv_indev_active();
    if (in && lv_indev_get_scroll_obj(in)) return;
    if (labs(dx) > labs(dy)) { if (leaning) on_base_drag(0, 0, true); return; }
    bool up = dy < 0;
    bool can = up ? can_lift_schedule() : app.state == ST_ALARM && app.snoozes < MAX_SNOOZES;
    if (!can) return;
    int32_t travel = labs(dy) - 6;
    if (travel < 0) travel = 0;
    int32_t ty = (int32_t)lroundf(40.0f * (1.0f - expf(-(float)travel / 80.0f)));   /* gives, then resists */
    lv_anim_delete(pg, lean_y);
    lv_obj_set_style_translate_y(pg, up ? -ty : ty, 0);
    drawer_refresh();
    leaning = true;
}

static void set_night_lock(bool lock, bool rewards_only)
{
    if (lock == app.night_lock && rewards_only == app.rewards_only) return;
    app.night_lock = lock;
    app.rewards_only = rewards_only;
    ui_show(app.pg_rewards, !lock);
    ui_show(app.pg_chores, !lock && !rewards_only);
    lv_obj_add_flag(app.carousel, LV_OBJ_FLAG_SCROLLABLE);
    go_page(lock ? 1 : (rewards_only && app.page == 2 ? 1 : app.page), false);
    if (lock) lv_obj_remove_flag(app.carousel, LV_OBJ_FLAG_SCROLLABLE);
}

/* ================================================================ Playtime */
void mytoki_open_playtime(void);
void mytoki_open_pet(void);
static void read_out(void);

/* ================================================================ actions */
/* The morning starts when the child does: until the button says I'm up (or, with no alarm, the
 * first thing is done on the Wake Up row) MyToki waits on Wake Up, the morning laid out from now.
 * From that moment it runs: Wake Up, breakfast and whatever else comes before School start then and
 * are fitted in before it (logic_morning). Nobody came by the time School (or what else holds its
 * time) starts: the morning is over, and the day shows as planned. */
static void morning_follow(void)
{
    int w = logic_morning_wake(app.plan, NULL);
    if (w < 0 || app.plan->tasks[w].done_at >= 0 || app.plan->tasks[w].started_at >= 0) return;
    logic_morning(app.plan, app.now_s / 60);
}

static void morning_up(void)
{
    int until, w = logic_morning_wake(app.plan, &until);
    if (w < 0 || app.up_s >= 0) return;
    day_task_t *t = &app.plan->tasks[w];
    if (t->started_at >= 0 || app.now_s < (int32_t)t->plan_start * 60 || app.now_s >= (int32_t)until * 60) return;
    app.up_s = app.now_s;
    t->started_at = app.now_s;
    logic_morning(app.plan, app.now_s / 60);
    send("im_up", "task_id", t->id, 0);
    save_progress();
}

static void finish_task_at(int i, int32_t at_s)
{
    day_task_t *t = &app.plan->tasks[i];
    if (t->done_at >= 0) return;
    t->done_at = at_s;
    if (t->system == SYS_WAKE) {
        if (app.up_s < 0) morning_up();
        else logic_morning(app.plan, app.up_s / 60);   /* what is left of a late morning runs from here */
    }
    app.reapply_until_s = app.now_s + SYNC_GRACE_S + REFRESH_MS / 1000 * 2;
    int32_t spent = at_s - logic_start(&app.now, app.plan, i) * 60;
    char at[8];
    snprintf(at, sizeof at, "%02d:%02d", (int)(at_s / 3600), (int)(at_s / 60 % 60));
    char json[220];
    snprintf(json, sizeof json, "{\"type\":\"task_done\",\"task_id\":\"%s\",\"child_id\":\"%s\",\"date\":\"%s\",\"at\":\"%s\",\"value\":%d}",
             t->id, app.plan->child.id, app.today, at, (int)(spent > 0 ? spent : 0));
    hal_send(json);
    save_progress();
}

static void finish_task(int i) { finish_task_at(i, app.now_s); }

/* A tap on a chore checks it, or unchecks one checked by mistake; the server hears either. */
static void on_chore(int i)
{
    day_chore_t *c = &app.plan->chores[i];
    c->done = !c->done;
    app.chore_at[i] = app.now_s;
    app.reapply_until_s = app.now_s + SYNC_GRACE_S + REFRESH_MS / 1000 * 2;
    send(c->done ? "chore_done" : "chore_undo", "task_id", c->id, 0);
    save_progress();
    if (c->done) {
        hal_play(HAL_SOUND_DONE);
        pet_react(chores_page_pet(), PET_CLIP_CELEBRATE);
    } else {
        hal_play(HAL_SOUND_TICK);
    }
    chores_page_render(app.plan, app.now_s / 60, app.plan->child.picture);
}

/* the task now tapped on the schedule: the sheet goes and the button's action happens at home. A tap
 * is a press and a let-go, so where the button would finish the task it only shows "Hold to finish":
 * with no let-go the ring filled by itself and the tap finished the task (audit, 2026-12-17). */
static void on_sched_now(void)
{
    overlays_close_all();
    mytoki_button();
    mytoki_button_up();
}

/* a chore ticked (or unticked) from the schedule wheel */
static void on_sched_chore(int i)
{
    on_chore(i);
    if (app.plan->chores[i].done) pet_react(home_pet(), PET_CLIP_CELEBRATE);
    schedule_refresh(app.plan, &app.now, app.now_s / 60);
}

/* The stars to spend: all of them. One asked for stays counted until a grown-up says yes (Figma
 * Rewards · Shop · Asked: "26 to spend" with a treat asked); the yes takes them. */
static int available_stars(void)
{
    int s = app.plan->child.stars;
    return s < 0 ? 0 : s;
}

/* Ask tapped on a shelf: the request goes at once (the button is the choice, no screen to confirm
 * it), and the shelf says Asked */
static void on_reward_tap(int i)
{
    day_reward_t *r = &app.plan->rewards[i];
    if ((r->state != REWARD_NONE && r->state != REWARD_DENIED) || available_stars() < r->cost) return;
    r->state = REWARD_WAITING;
    send("reward_request", "reward_id", r->id, r->cost);
    save_progress();
    hal_play(HAL_SOUND_CHIME);
    rewards_page_asked(r->id);
    rewards_page_render(app.plan, available_stars(), app.plan->child.picture);
}

static void on_other_done(int task)
{
    finish_task(task);
    hal_play(HAL_SOUND_DONE);
    logic_now(app.plan, app.now_s, &app.now);
    others_refresh(app.plan, &app.now, app.now_s);
}

/* A wheel option as Biscuit's activity ("Draw" -> drawing). */
static pet_activity_t activity_for_option(const char *opt)
{
    char k[24];
    lower(k, sizeof k, opt);
    if (any(k, ART, false) || strstr(k, "draw") || strstr(k, "colo")) return PET_ACT_DRAWING;
    if (strstr(k, "read") || strstr(k, "book")) return PET_ACT_READING;
    if (strstr(k, "bubble")) return PET_ACT_BUBBLES;
    for (const char *const *w = OUT; *w; w++) if (strstr(k, *w)) return PET_ACT_OUTSIDE;
    if (is_sports(k) || strstr(k, "dance")) return PET_ACT_SPORTS;
    if (any(k, GAME, false)) return PET_ACT_GAMING;
    return pet_pick_free_time_activity();
}

static void on_home(home_event_t ev, int arg)
{
    switch (ev) {
    case HOME_TAP_REWARDS: go_page(0, true); break;
    case HOME_TAP_CHORES: go_page(2, true); break;
    case HOME_TAP_NEXT: schedule_open(app.plan, &app.now, app.now_s / 60, app.plan->child.picture, on_sched_chore); break;
    case HOME_TAP_CARD:
        if (app.state == ST_EVENT && app.now.nstill) others_open(app.plan, &app.now, app.now_s, on_other_done);
        else if (app.state == ST_EVENT) go_page(2, true);   /* "2 chores left today": the chores */
        else if (app.state == ST_TASK && app.focus >= 0 && steps_all(app.focus)) {   /* "All done!" tapped: the list again, to uncheck one */
            app.steps_peek = app.focus;
            app.steps_peek_until = now_ms() + STEPS_PEEK_MS;
            tick(NULL);
        }
        break;
    case HOME_TAP_PLAY: app.free_pet_view = true; break;
    case HOME_TAP_WHEEL: app.free_pet_view = false; app.pet_view_at = 0; break;
    case HOME_HOLD_PET: mytoki_open_pet(); break;
    case HOME_TAP_PET: {
        if ((app.state == ST_FREE && app.now.free_remaining - GET_READY_S > 0) || app.state == ST_FREE_DAY || app.state == ST_REST) { mytoki_open_playtime(); break; }
        static const char *const HI[] = { "Hi!", "We\xE2\x80\x99ve got this!", "Happy to see you!", "What\xE2\x80\x99s next?" };
        if (app.state == ST_ALARM || app.state == ST_SNOOZE) { say(NULL, "I\xE2\x80\x99m up! Are you?", 2500); break; }
        if (app.state == ST_SLEEPY || app.state == ST_DAY_OVER || app.state == ST_BEDTIME) say(NULL, "Zzz\xE2\x80\xA6", 2500);
        else say(NULL, HI[hal_random_u32() % 4], 2500);
        break;
    }
    case HOME_WHEEL_RESULT:
        app.free_act = activity_for_option(app.plan->wheel[arg]);
        app.pet_view_at = now_ms() + PET_VIEW_MS;
        if (!app.pet_view_at) app.pet_view_at = 1;
        break;
    case HOME_TAP_SPEAKER: read_out(); break;
    case HOME_TAP_PLAYTIME: mytoki_open_playtime(); break;
    case HOME_TAP_STEP:
        if ((app.state == ST_TASK || app.state == ST_EVENT_PREP) && app.focus >= 0 && arg >= 0 && arg < 16) {
            set_step(app.focus, arg, !(app.ticks[app.focus] & (1u << arg)));
            tick(NULL);
        }
        break;
    }
}

static void on_retry(int unused)
{
    (void)unused;
    app.retry_at = 0;
    app.fetching = true;
    app.last_fetch = now_ms();
    if (system_showing() != SYS_SCREEN_PAIRING) system_show(SYS_SCREEN_LOADING, NULL, NULL);
    hal_request_day();
}

/* "I'm up" answers the Wake Up row. With no steps of its own there's nothing left of it (its time was
 * for getting up), so it's done and the next thing starts now, the ones behind it moving up, as Done
 * pressed early would; with steps (Pee, Brush teeth) it stays for them. User, 2026-10-22: "Wake Up"
 * with 15 minutes on it read as 15 minutes to get out of bed. */
static void start_next_now(void);
static void imup_moves_on(void)
{
    int w = app.now.current;
    if (w < 0) return;
    const day_task_t *t = &app.plan->tasks[w];
    if (t->system != SYS_WAKE || t->nsteps || t->done_at >= 0) return;
    finish_task(w);
    start_next_now();
}

/* The next task starts now if it can move (the ones behind it move up), as Done pressed early does;
 * an event, School, a meal or a set time can't, so the time until it is free time. */
static void start_next_now(void)
{
    logic_now(app.plan, app.now_s, &app.now);
    if (app.now.current >= 0) return;   /* something is on already (a late morning starts its next row at once) */
    if (!app.now.nupcoming) return;
    int nx = app.now.upcoming[0];
    if (!logic_can_pull(app.plan, nx, app.now_s)) return;
    char id[40];
    snprintf(id, sizeof id, "%s", app.plan->tasks[nx].id);
    logic_pull_forward(app.plan, nx, app.now_s);
    send("next_now", "task_id", id, 0);
    logic_now(app.plan, app.now_s, &app.now);
}

/* ================================================================ which screen, and its view */
static state_t derive(void)
{
    const logic_now_t *n = &app.now;
    app.focus = -1;
    if (app.done_task >= 0) {
        if ((int32_t)(now_ms() - app.done_until) < 0) { app.focus = app.done_task; return ST_DONE; }
        finish_task_at(app.done_task, app.done_press_s);
        app.done_task = -1;
        logic_now(app.plan, app.now_s, &app.now);
    }
    if (app.plan->rest_day) {
        /* a rest day has no plans, but it still has a night: Goodnight from bedtime on, asleep until
         * wake-up (it used to say "Cozy rest day", with Games, at three in the morning; audit, 2026-12-17) */
        if (n->day_over) return ST_DAY_OVER;
        for (int i = 0; i < app.plan->ntasks; i++)
            if (app.plan->tasks[i].system == SYS_BEDTIME && app.now_s >= (int32_t)app.plan->tasks[i].start * 60) { app.focus = i; return ST_BEDTIME; }
        if (n->before_wake) return ST_SLEEPY;
        return ST_REST;
    }
    if (n->day_over) return ST_DAY_OVER;
    /* the morning alarm: from wake-up until the button says I'm up. It rings for half an hour at
     * most, then waits quietly. Nobody pressed it by the time School (or whatever else holds its
     * time) starts: the morning is over, with no "You're up!", and the day shows as it is. */
    int until, wake_row = logic_morning_wake(app.plan, &until);
    if (app.plan->child.alarm && n->has_timed && !n->before_wake && !app.alarm_ack && !app.imup_until
        && app.now_s >= (wake_row >= 0 ? (int32_t)until * 60 : (int32_t)n->wake * 60 + ALARM_RING_S)) {
        app.alarm_ack = true;
        app.snooze_until = 0;
        save_progress();
    }
    if (app.plan->child.alarm && n->has_timed && !n->before_wake && !app.alarm_ack) {
        app.focus = n->current;
        if (app.imup_until && (int32_t)(now_ms() - app.imup_until) < 0) return ST_IM_UP;
        if (!app.imup_until) return app.now_s < app.snooze_until ? ST_SNOOZE : ST_ALARM;
        app.imup_until = 0;
        app.alarm_ack = true;
        save_progress();
        app.focus = -1;
        morning_up();   /* the morning runs from here */
        logic_now(app.plan, app.now_s, &app.now);
        imup_moves_on();
    }
    if (n->current >= 0) {
        const day_task_t *c = &app.plan->tasks[n->current];
        app.focus = n->current;
        if (c->system == SYS_BEDTIME) return ST_BEDTIME;
        if (c->system == SYS_SCHOOL) {
            /* its get-ready time first (a parent can give School get-ready steps, like an outing) */
            if (c->event_start >= 0 && app.now_s / 60 < c->event_start) return steps_all(n->current) ? ST_EVENT_READY : ST_EVENT_PREP;
            int at = c->event_start >= 0 ? c->event_start : n->start[n->current];
            return app.now_s < at * 60 + SCHOOL_OFF_S ? ST_SCHOOL_OFF : ST_SCHOOL;
        }
        if (c->event) {
            if (app.now_s / 60 < c->event_start) {
                bool all = steps_all(n->current);
                return all ? ST_EVENT_READY : ST_EVENT_PREP;
            }
            return ST_EVENT;
        }
        if (n->waiting[n->current]) return ST_WAIT_START;
        return ST_TASK;
    }
    if (n->before_wake) return ST_SLEEPY;
    /* the first minutes home after school */
    if (app.school_task >= 0 && !app.welcome_ack) {
        int32_t end = app.plan->tasks[app.school_task].end * 60;
        if (app.now_s >= end && app.now_s < end + WELCOME_S) return ST_WELCOME;
    }
    /* bedtime soon: the routine (or bed) is the next thing and starts within ten minutes */
    if (n->nupcoming) {
        int nx = n->upcoming[0];
        const day_task_t *t = &app.plan->tasks[nx];
        int32_t start = n->start[nx] * 60;
        if ((t->bedtime_routine || t->system == SYS_BEDTIME) && start > app.now_s && start - app.now_s <= BED_SOON_S) return ST_BED_SOON;
    }
    if (n->free) return ST_FREE;
    if (n->nupcoming) return ST_WAITING;
    return n->has_timed ? ST_ALL_DONE : ST_FREE_DAY;
}

/* "3:42 pm" */
static void fmt_clock(char *buf, size_t n, int minutes)
{
    ui_fmt_time(buf, n, minutes);
    size_t l = strlen(buf);
    snprintf(buf + l, n - l, " %s", ui_ampm(minutes));
}

/* The night clock (Figma Wind down · Night clock): the handheld on its dock after Goodnight. */
/* The night pill: the alarm that rings next, "Alarm set for 7:00" (the alarm icon), or with no alarm
 * "Wake up at 8:30" (the sun). Before midnight that's tomorrow's; after, today's. Picture view: the
 * icon and the time only. */
static void alarm_pill(home_view_t *v)
{
    const day_plan_t *p = app.plan;
    bool tonight = app.state == ST_BEDTIME || app.state == ST_DAY_OVER;
    int wake = tonight && p->child.next_wake >= 0 ? p->child.next_wake : app.now.wake;
    bool alarm = tonight ? p->child.next_alarm : p->child.alarm;
    char w[8];
    ui_fmt_time(w, sizeof w, wake);
    v->below = BELOW_TIME;
    v->pill_tone = PILL_NIGHT;
    snprintf(v->status_icon, sizeof v->status_icon, "%s", alarm ? "alarm" : "sun");
    snprintf(v->status, sizeof v->status, alarm ? "Alarm set for %s" : "Wake up at %s", w);
}

/* Figma "Wind down · Night clock (docked)": the big time, "Charging · 52%" under it, Biscuit asleep
 * and the alarm's pill at the foot. */
static void night_clock(home_view_t *v)
{
    const int now_m = app.now_s / 60;
    v->clock = true;
    ui_fmt_time(v->clock_text, sizeof v->clock_text, now_m);
    alarm_pill(v);
    v->timer_show = false;
    v->mood = PET_MOOD_SLEEP;
    v->pet_dim = 128;
    v->sides = v->dots = false;
    v->bottom = BOTTOM_NONE;
    snprintf(v->note, sizeof v->note, "Charging \xC2\xB7 %d%%", hal_battery());
}

static void next_from(home_view_t *v, int first)
{
    const logic_now_t *n = &app.now;
    int idx = -1, k0 = 0;
    for (int k = 0; k < n->nupcoming; k++) if (n->upcoming[k] != app.focus) { idx = n->upcoming[k]; k0 = k; break; }
    if (first >= 0) { idx = first; k0 = -1; }
    if (idx < 0) { v->bottom = BOTTOM_NONE; return; }
    const day_task_t *t = &app.plan->tasks[idx];
    v->bottom = BOTTOM_NEXT;
    snprintf(v->next_icon, sizeof v->next_icon, "%s", t->icon);
    snprintf(v->next_title, sizeof v->next_title, "%s", t->title);
    int start = t->event_start >= 0 ? t->event_start : n->start[idx];   /* an event's, or School's after its get-ready time */
    ui_fmt_time(v->next_time, sizeof v->next_time, start);
    int more = 0;
    for (int i = 0; i < app.plan->ntasks; i++) if (app.plan->tasks[i].done_at < 0 && n->start[i] > start) more++;
    (void)k0;
    v->peeks = (int8_t)(more > 2 ? 2 : more);
}

/* A night streak's row, shown under Biscuit at bedtime instead of the note. */
static bool night_stars(home_view_t *v)
{
    for (int i = 0; i < app.plan->nstreaks; i++) {
        const day_streak_t *s = &app.plan->streaks[i];
        if (!s->night || s->count >= s->goal) continue;
        v->bottom = BOTTOM_STARS;
        snprintf(v->star_icon, sizeof v->star_icon, "%s", s->icon);
        v->star_goal = s->goal;
        v->star_count = s->count;
        v->star_prize = s->prize;
        return true;
    }
    return false;
}

/* A step's picture for the younger child (steps have none of their own): from its words, else the
 * task's own icon. */
static const char *step_picture(const char *text, const char *task_icon)
{
    static const struct { const char *w, *icon; } W[] = {
        { "teeth", "toothbrush" }, { "brush", "toothbrush" }, { "toilet", "toilet" }, { "potty", "toilet" },
        { "wash", "soap" }, { "hand", "soap" }, { "face", "soap" }, { "bath", "bath" }, { "shower", "shower" },
        { "shoe", "shoes" }, { "cleat", "shoes" }, { "boot", "shoes" }, { "sock", "sock" }, { "pant", "pants" },
        { "trouser", "pants" }, { "jeans", "pants" }, { "shorts", "pants" },
        { "shirt", "shirt" }, { "dress", "shirt" }, { "pajama", "shirt" }, { "pyjama", "shirt" }, { "clothes", "shirt" },
        { "coat", "shirt" }, { "jacket", "shirt" }, { "bag", "backpack" }, { "backpack", "backpack" },
        { "lunch", "sandwich" }, { "snack", "apple" }, { "water", "water" }, { "bottle", "water" }, { "book", "book" },
        { "read", "book" }, { "story", "book" }, { "bed", "bed" }, { "ball", "ball" }, { "breakfast", "meal" },
        { "eat", "meal" }, { "toy", "brick" }, { "tidy", "sparkles" }, { "hair", "sparkles" }, { "light", "moon" },
    };
    char k[64];
    lower(k, sizeof k, text);
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) if (word(k, W[i].w, true)) return W[i].icon;
    return task_icon && *task_icon ? task_icon : "check";
}

/* The younger child (4-5; Figma "Younger child" in 1460:9008): the same screens and words, leaning on
 * pictures. The Sky (the sun, or the moon at night) instead of the clock, Big titles, no pills or
 * times (the ring shows the time), the room in its circle wherever the timer runs, one step at a
 * time in a lime circle, Biscuit's words said out loud, the game pad for Games. The night screens a
 * grown-up reads (asleep, woken in the night, docked) keep the clock and the alarm's pill. */
static void younger_view(home_view_t *v)
{
    const day_plan_t *p = app.plan;
    const logic_now_t *n = &app.now;
    v->picture = true;
    const day_task_t *t = app.focus >= 0 ? &p->tasks[app.focus] : NULL;
    if (v->clock || app.state == ST_DAY_OVER || (app.state == ST_SLEEPY && n->wake - app.now_s / 60 > 60)) return;
    snprintf(v->sky, sizeof v->sky, "%s", ui_sky());
    v->clock_line[0] = 0;
    v->title_big = true;
    v->late_chip = false;
    /* no minutes for the younger child, the ring shows them; except in free time, where "25 min left"
     * stays as the older child has it (user, 2026-12-08: "Noora's doesn't show how much free time left") */
    const bool free_left = app.state == ST_FREE && v->below == BELOW_TIME;
    if (!free_left && (v->below == BELOW_TIME || v->below == BELOW_STATUS || v->below == BELOW_FREE)) { v->status[0] = 0; v->below = BELOW_TEXT; }
    if (free_left) { v->sky[0] = 0; v->title_big = false; }   /* the pill has the kite in it: no second one over it; and it sits at the top, as the older child's (Big puts it at the foot, under the games button) */
    /* the room in its 438 circle wherever the timer runs (the snooze keeps its faded bedroom) */
    if (v->timer_show && (v->graphic == GRAPHIC_FULL || v->graphic == GRAPHIC_FADED) && app.state != ST_SNOOZE) v->graphic = GRAPHIC_INSET;
    switch (v->mid) {
    case MID_STEPS:
        /* one step at a time: the first not ticked, in the circle; no Next under it (Figma Younger ·
         * Get dressed) */
        v->mid = MID_STEP;
        v->title_big = false;
        v->sky[0] = 0;
        v->bottom = BOTTOM_NONE;
        v->dots = v->sides = false;
        for (int i = 0; i < v->steps_total && i < HOME_STEPS_MAX; i++)
            snprintf(v->step_icon[i], sizeof v->step_icon[i], "%s", step_picture(v->step_text[i], t ? t->icon : ""));
        break;
    case MID_COUNTDOWN:
        /* the last two minutes: no numbers, Biscuit says so */
        v->mid = MID_PET;
        v->graphic = GRAPHIC_INSET;
        snprintf(v->say, sizeof v->say, "Almost done!");
        break;
    case MID_OVERDUE: {
        /* Figma Younger · Task · Running late: the amber ring, the task's own picture in the Sky, the
         * worm eating the play it's taking (two big dots, the play in an amber circle) */
        v->timer_tone = TIMER_HURRY;
        v->timer_pulse = false;
        const reserve_t *r = &n->reserve;
        if (v->worm_off) {
            snprintf(v->overdue_text, sizeof v->overdue_text, "Almost done?");
        } else if (r->free_reserve || app.state == ST_WAIT_START) {
            snprintf(v->overdue_text, sizeof v->overdue_text, app.state == ST_WAIT_START ? "Start now to keep playtime" : "Finish up to keep playtime");
            snprintf(v->worm_icon, sizeof v->worm_icon, "kite");   /* what it eats: free time's own picture, never one activity's */
        } else if (r->reserve_task >= 0) {
            const day_task_t *rt = &p->tasks[r->reserve_task];
            snprintf(v->overdue_text, sizeof v->overdue_text, "Finish up to keep %s", rt->title);
            snprintf(v->worm_icon, sizeof v->worm_icon, "%s", rt->icon[0] ? picture_icon(rt->icon, rt->title) : "clock");
        } else {
            snprintf(v->overdue_text, sizeof v->overdue_text, "Almost done?");
        }
        break;
    }
    default:
        break;
    }
    /* free time with Biscuit: the game pad instead of Next (not while he says a grown-up's free time) */
    bool gift = !strncmp(app.say_key, "free:", 5) && (int32_t)(now_ms() - app.say_until) < 0;
    (void)gift;   /* (until 2026-12-02 the round game pad and wheel stood here: now he is the button) */
    /* a note the button answers leads with a picture of what the press starts, not a stopwatch */
    if (v->card != CARDPOS_NONE && v->card_end == CARD_END_BUTTON && !strcmp(v->card_icon, "timer")) {
        const day_task_t *st = app.state == ST_DONE && app.done_next >= 0 ? &p->tasks[app.done_next]
                             : app.state == ST_FREE && n->nupcoming ? &p->tasks[n->upcoming[0]] : t;
        if (st && st->icon[0]) snprintf(v->card_icon, sizeof v->card_icon, "%s", picture_icon(st->icon, st->title));
    }
}

/* 0..1000 of the timer still lit */
static int16_t share_left(int32_t left, int32_t total)
{
    if (total <= 0 || left <= 0) return 0;
    int32_t v = (int32_t)((int64_t)left * 1000 / total);
    return (int16_t)(v > 1000 ? 1000 : v);
}

/* MyToki 2's rule (Figma Task · 10 min or more / Under 10 min): with 10 minutes or more left the room
 * fills the screen and the timer shows what's left in mint; under 10 the room fades to 30% behind
 * Biscuit, the whole timer and the pill turn amber. `calm` is the pill's tone with time to spare. */
static void timed(home_view_t *v, int mins_left, int32_t rem, int32_t total, pill_tone_t calm)
{
    v->timer_show = true;
    if (mins_left < 10) {
        v->graphic = GRAPHIC_FADED;
        v->timer_tone = TIMER_HURRY;
        v->timer_left = 1000;
        v->pill_tone = PILL_HURRY;
    } else {
        v->graphic = GRAPHIC_FULL;
        v->timer_tone = TIMER_PLENTY;
        v->timer_left = share_left(rem, total);
        v->pill_tone = calm;
    }
}

/* How much of the time the worm is eating is gone, 0..1000: its length along the bar. */
static uint16_t eaten_frac(const reserve_t *r)
{
    if (r->reserve_total <= 0) return 1000;
    int32_t left = r->reserve_remaining < 0 ? 0 : r->reserve_remaining > r->reserve_total ? r->reserve_total : r->reserve_remaining;
    return (uint16_t)(1000 - (int64_t)left * 1000 / r->reserve_total);
}

/* The running-late screen (Figma Task · Running late): no room, the coral timer breathing. */
static void late(home_view_t *v)
{
    v->mid = MID_OVERDUE;
    v->late_chip = true;
    v->timer_show = true;
    v->timer_tone = TIMER_LATE;
    v->timer_left = 1000;
    v->timer_pulse = true;
}

/* A note the button answers (Figma "Note"): a step, "Press to start". */
static void button_note(home_view_t *v, const char *icon, const char *text)
{
    v->card = CARDPOS_LOW;
    snprintf(v->card_icon, sizeof v->card_icon, "%s", icon ? icon : "");
    snprintf(v->card_text, sizeof v->card_text, "%s", text);
    v->card_end = CARD_END_BUTTON;
    v->cue = true;   /* the arc at the check button: the one sign that a press does something here */
}

static void build_view(home_view_t *v)
{
    memset(v, 0, sizeof *v);
    const day_plan_t *p = app.plan;
    const logic_now_t *n = &app.now;
    const int now_m = app.now_s / 60;
    char buf[96], len[24];
    v->sides = v->dots = true;
    v->title_color = C_TEXT;
    v->icon_color = C_TEXT;
    v->force_clip = -1;
    v->mood = PET_MOOD_HAPPY;
    v->mid = MID_PET;
    v->graphic = GRAPHIC_FULL;
    v->pill_tone = PILL_CALM;
    ui_fmt_clock(v->clock_line, sizeof v->clock_line, now_m);
    const day_task_t *t = app.focus >= 0 ? &p->tasks[app.focus] : NULL;

    switch (app.state) {
    case ST_TASK: {
        snprintf(v->icon, sizeof v->icon, "%s", t->icon);
        /* the Wake Up row: "Wake up" with its minutes read as time to get out of bed (the alarm says
         * good morning) */
        snprintf(v->title, sizeof v->title, "%s", t->system == SYS_WAKE ? "Wake up" : t->title);
        pet_activity_t act = activity_for(t);
        char k[48];
        lower(k, sizeof k, t->title);
        v->mood = t->system == SYS_WAKE || strstr(k, "wake") || strstr(k, "morning") ? PET_MOOD_EXCITED
                : act == PET_ACT_SLEEPING ? PET_MOOD_SLEEP : n->drowsy ? PET_MOOD_DROWSY : PET_MOOD_HAPPY;
        v->activity = act;
        for (const char *const *w = WIND_DOWN; *w; w++)
            if (strstr(k, *w)) { v->activity = PET_ACT_NONE; v->mood = PET_MOOD_DROWSY; v->wake = true; }   /* his bedroom (Figma Wind down) */
        if (n->paused >= 0) {
            snprintf(buf, sizeof buf, "paused:%s", p->tasks[n->paused].id);
            char line[64];
            snprintf(line, sizeof line, "%s after this!", p->tasks[n->paused].title);   /* its name as it is everywhere else */
            say(buf, line, 600000);
        }
        if (n->overdue) {
            late(v);
            /* what to do, then what it saves (it used to say only what was being lost: "Piano
             * practice is eating up your free time"; audit, 2026-12-02). The title names the task. */
            const reserve_t *r = &n->reserve;
            if (!p->child.worm) {
                /* the worm turned off (a child who worries about time): the time is still taken from
                 * free time and the nice-to-have tasks, nothing says so */
                snprintf(v->overdue_text, sizeof v->overdue_text, "%s is taking a little longer today", t->title);
                v->worm_off = true;
            } else if (r->free_reserve) {
                snprintf(v->overdue_text, sizeof v->overdue_text, "Finish up to keep your free time");
                v->worm_frac = eaten_frac(r);
                snprintf(v->worm_icon, sizeof v->worm_icon, "kite");
            } else if (r->reserve_task >= 0) {
                snprintf(v->overdue_text, sizeof v->overdue_text, "Finish up to keep time for %s", p->tasks[r->reserve_task].title);
                v->worm_frac = eaten_frac(r);
                snprintf(v->worm_icon, sizeof v->worm_icon, "%s", p->tasks[r->reserve_task].icon[0] ? p->tasks[r->reserve_task].icon : "clock");
            } else {
                snprintf(v->overdue_text, sizeof v->overdue_text, "%s is taking a little longer today", t->title);
                v->worm_frac = 1000;
            }
        } else {
            int left = logic_minutes_left(n, p, app.focus, app.now_s);
            v->below = BELOW_TIME;
            snprintf(v->status, sizeof v->status, "%s left", hr_min(len, sizeof len, left));
            snprintf(v->status_icon, sizeof v->status_icon, "timer");
            int32_t total = (t->end - n->start[app.focus]) * 60, rem = t->end * 60 - app.now_s;
            if (n->run_start[app.focus] >= 0) {   /* started by the button: its own full length from the press */
                total = (t->end - t->start) * 60;
                rem = logic_run_remaining(n, p, app.focus, app.now_s);
            }
            timed(v, left, rem, total, PILL_CALM);
            if (left < 10) v->sides = false;
            /* the last two minutes (Figma Task · Under 2 min left): "1:46 left" in the middle, no room
             * and no pill; the timer stays amber */
            if (rem < 120 && rem >= 0 && !t->nsteps) {
                v->mid = MID_COUNTDOWN;
                snprintf(v->countdown, sizeof v->countdown, "%d:%02d", (int)(rem / 60), (int)(rem % 60));
                v->below = BELOW_TEXT;
                v->status[0] = 0;
            }
        }
        if (n->overdue) v->sides = false;
        bool peek = app.steps_peek == app.focus && (int32_t)(now_ms() - app.steps_peek_until) < 0;
        if (t->nsteps && (!steps_all(app.focus) || peek)) {
            /* the steps as a checklist that turns, no room (Figma Morning · Get dressed, the same as
             * Going out · Get ready): checked in any order by a tap or the button, unchecked by a tap */
            v->mid = MID_STEPS;
            v->sides = false;
            v->steps_total = (int8_t)t->nsteps;
            v->steps_ticked = app.ticks[app.focus];
            for (int i = 0; i < t->nsteps && i < HOME_STEPS_MAX; i++) snprintf(v->step_text[i], sizeof v->step_text[i], "%s", t->steps[i].text);
        } else if (t->nsteps && !n->overdue) {
            /* all checked on a Must finish task: "All done!" with the button at its end; one more press
             * finishes it (user, 2026-10-21; the day waits for Done). Other tasks move on by themselves
             * (auto_next). A tap on the note brings the list back to uncheck one. */
            button_note(v, "check", "All done!");
            v->cue = true;
        }
        if (t->nsteps && steps_all(app.focus)) v->cue = true;   /* the arc at the check button lights up */
        next_from(v, -1);
        if (n->overdue) { v->bottom = BOTTOM_NONE; v->dots = false; }   /* Figma Task · Running late: the sentence takes the foot */
        /* Figma: his greeting at wake-up and dinner only, as the task starts */
        /* (after the alarm, "You're up! Let's go!" was the greeting) */
        bool greets = (t->system == SYS_WAKE ? !app.alarm_ack : strstr(k, "wake") || strstr(k, "morning"))
                   || t->system == SYS_DINNER || strstr(k, "dinner") || t->say[0];
        if (!n->overdue && v->card == CARDPOS_NONE && v->graphic == GRAPHIC_FULL && greets) {
            snprintf(buf, sizeof buf, "task:%s", t->id);
            char tmp[64];
            say(buf, prompt_for(t, tmp, sizeof tmp), SAY_MS);
        }
        break;
    }
    case ST_DONE: {
        snprintf(v->icon, sizeof v->icon, "%s", t->icon);
        snprintf(v->title, sizeof v->title, "%s", t->title);
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "Done!");
        snprintf(v->status_icon, sizeof v->status_icon, "check");
        v->pill_tone = PILL_DONE;
        v->force_clip = PET_CLIP_CELEBRATE;
        /* done early: the next task can start now; a press while the offer lasts pulls it forward */
        if (app.done_next >= 0 && logic_can_pull(p, app.done_next, app.now_s)) {
            snprintf(buf, sizeof buf, "Press for %s", p->tasks[app.done_next].title);
            button_note(v, "timer", buf);
            next_from(v, app.done_next);
        } else {
            next_from(v, -1);
            snprintf(v->say, sizeof v->say, "Great job!");
        }
        break;
    }
    case ST_WAIT_START: {
        /* waiting for the button: the timer full and still, the full length ahead */
        snprintf(v->icon, sizeof v->icon, "%s", t->icon);
        snprintf(v->title, sizeof v->title, "%s", t->title);
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "Takes %s", hr_min(len, sizeof len, t->end - t->start));   /* Figma Task · Press to start */
        snprintf(v->status_icon, sizeof v->status_icon, "clock");
        v->timer_show = true;
        v->timer_tone = TIMER_PLENTY;
        v->timer_left = 1000;
        v->mood = PET_MOOD_HAPPY;
        v->force_clip = PET_CLIP_CURIOUS;
        const reserve_t *r = &n->reserve;
        if (!p->child.worm) {
            /* the worm turned off: the wait takes its time without a word, "Press to start" stays */
        } else if (r->free_reserve && r->reserve_remaining < r->reserve_total) {
            /* the wait is eating the day the way running late does */
            late(v);
            v->late_chip = false;
            snprintf(v->overdue_text, sizeof v->overdue_text, "Start now to keep your free time");
            v->worm_frac = eaten_frac(r);
            snprintf(v->worm_icon, sizeof v->worm_icon, "kite");
        } else if (!r->free_reserve && r->reserve_task >= 0) {
            late(v);
            v->late_chip = false;
            snprintf(v->overdue_text, sizeof v->overdue_text, "Start now to keep time for %s", p->tasks[r->reserve_task].title);
            v->worm_frac = eaten_frac(r);
            snprintf(v->worm_icon, sizeof v->worm_icon, "%s", p->tasks[r->reserve_task].icon[0] ? p->tasks[r->reserve_task].icon : "clock");
        }
        button_note(v, "timer", "Press to start");
        next_from(v, -1);
        /* with the worm on, its sentence takes the foot, as when a task runs late: Next in the drawer
         * lay over it and nothing said what was being eaten (user, 2026-12-08) */
        if (v->mid == MID_OVERDUE) { v->bottom = BOTTOM_NONE; v->dots = false; v->sides = false; }
        break;
    }
    case ST_EVENT_PREP:
    case ST_EVENT_READY: {
        bool ready = app.state == ST_EVENT_READY;
        char shortname[24];
        first_word(shortname, sizeof shortname, t->title);
        int mins = t->event_start - now_m;
        snprintf(v->icon, sizeof v->icon, "backpack");
        snprintf(v->title, sizeof v->title, ready ? "You\xE2\x80\x99re ready!" : "Get ready");
        snprintf(v->status, sizeof v->status, "%s in %s", shortname, hr_min(len, sizeof len, mins));
        v->below = BELOW_TIME;
        snprintf(v->status_icon, sizeof v->status_icon, "%s", ready ? "check" : t->icon);
        int32_t total = (t->event_start - n->start[app.focus]) * 60, rem = t->event_start * 60 - app.now_s;
        timed(v, mins, rem, total, PILL_CALM);
        if (ready) v->pill_tone = PILL_DONE;
        v->mood = PET_MOOD_HAPPY;
        v->activity = PET_ACT_NONE;
        if (ready && (int32_t)(now_ms() - app.ready_until) < 0) v->force_clip = PET_CLIP_CELEBRATE;
        else if (!ready) v->force_clip = PET_CLIP_ENCOURAGE;
        if (!ready && t->nsteps) {
            /* the checklist turns like a wheel: the step done above, this one, the next below */
            v->mid = MID_STEPS;
            v->sides = false;
            v->steps_total = (int8_t)t->nsteps;
            v->steps_ticked = app.ticks[app.focus];
            for (int i = 0; i < t->nsteps && i < HOME_STEPS_MAX; i++) snprintf(v->step_text[i], sizeof v->step_text[i], "%s", t->steps[i].text);
        }
        app.say[0] = 0;   /* Figma Going out: no bubble; the note and the pill say it */
        next_from(v, app.focus);
        break;
    }
    case ST_EVENT: {
        snprintf(v->icon, sizeof v->icon, "%s", t->icon);
        snprintf(v->title, sizeof v->title, "%s", t->title);
        v->below = BELOW_TIME;
        int left = logic_minutes_left(n, p, app.focus, app.now_s);
        snprintf(v->status, sizeof v->status, "%s left", hr_min(len, sizeof len, left));
        snprintf(v->status_icon, sizeof v->status_icon, "timer");
        int32_t total = (t->end - t->event_start) * 60, rem = t->end * 60 - app.now_s;
        timed(v, left, rem, total, PILL_CALM);
        v->activity = activity_for(t);
        /* Figma Going out · At the event: "2 chores left today" (a tap goes to them) */
        int left_today = 0;
        for (int i = 0; i < p->nchores; i++) if (!p->chores[i].done && (p->chores[i].to < 0 || p->chores[i].to > now_m)) left_today++;
        if (left_today) v->chores_left = (int8_t)(left_today > 99 ? 99 : left_today);
        next_from(v, -1);
        break;
    }
    case ST_FREE: {
        int32_t rem = n->free_remaining, total = n->free_total;
        int left = (int)((rem + 59) / 60);
        snprintf(v->icon, sizeof v->icon, "kite");
        snprintf(v->title, sizeof v->title, "Free Time");
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "%s left", hr_min(len, sizeof len, left));
        snprintf(v->status_icon, sizeof v->status_icon, "kite");
        timed(v, left, rem, total, PILL_DONE);
        bool can_play = rem - GET_READY_S > 0, quiet = false;   /* quiet: the wheel or Biscuit's view, no note */
        const day_task_t *nx = n->nupcoming ? &p->tasks[n->upcoming[0]] : NULL;
        next_from(v, -1);
        if (!can_play) {
            /* the last five minutes (Figma Free time · Last 5 minutes, 1080:5604): his room fills
             * the screen again but faded to 30%, he stays solid, the timer and pill amber */
            v->graphic = GRAPHIC_FADED;
            v->mood = PET_MOOD_EXCITED;
            v->force_clip = PET_CLIP_CURIOUS;
            (void)nx;
        } else if (total > WHEEL_MIN_S && !app.free_pet_view) {
            /* Figma Free time · Spin: the clock and the time pill over the wheel (no title), Games
             * under it */
            quiet = true;
            v->title[0] = 0;
            v->clock_line[0] = 0;   /* the wheel is the screen: the time left over it, Games under it, nothing else (audit, 2026-12-02) */
            v->sides = false;
            v->mid = MID_WHEEL;
            v->bottom = BOTTOM_GAMES;
            v->dots = false;
        } else {
            /* Figma Free time · Play with Biscuit: the clock, the title and the pill, his room, tap
             * him to play */
            quiet = true;
            v->activity = app.free_act;
            /* a grown-up's free time just given: he says that first ("Free time! 15 minutes") */
            bool gift = !strncmp(app.say_key, "free:", 5) && (int32_t)(now_ms() - app.say_until) < 0;
            snprintf(v->say, sizeof v->say, "%s", gift ? app.say : "Tap to play!");
            v->tap_ring = can_play;   /* the lime ring pulses round him: a tap opens the games */
            /* and back to the wheel when there's time for it (after a spin, or the button brought
             * him home): Next over a small Spin button; the younger child's, a round wheel by Games */
            /* no buttons under him (user, 2026-12-02: "it should be understood that you can tap on the
             * rabbit"): the sparkles round him say so, Next stays on the hill, and the wheel's button is
             * among the games */
            (void)gift;
        }
        if (nx && logic_can_pull(p, n->upcoming[0], app.now_s) && v->card == CARDPOS_NONE && !quiet && can_play) {
            snprintf(buf, sizeof buf, "Press to start %s", nx->title);
            button_note(v, "timer", buf);
        }
        break;
    }
    case ST_WAITING:
        snprintf(v->icon, sizeof v->icon, "clock");
        snprintf(v->title, sizeof v->title, "Time to relax");
        snprintf(v->status, sizeof v->status, "Nothing to do right now");
        v->mood = PET_MOOD_HAPPY;   /* awake: with nothing on he used to nod off from 40 min before bed, which read as "gone to sleep" at dinner time */
        next_from(v, -1);
        break;
    case ST_ALARM: {
        snprintf(v->icon, sizeof v->icon, "sun");
        snprintf(v->title, sizeof v->title, "Good morning!");
        v->title_big = true;   /* Figma Morning · Alarm: Big, the pill at the foot */
        v->below = BELOW_TIME;
        /* the pill says what to do, not the time again (the clock is at the top): nothing on this
         * screen said the button means "I'm up" (audit, 2026-12-17). The pull down for five more
         * minutes is still unsaid: where to say it is a design question. */
        snprintf(v->status, sizeof v->status, "Press when you\xE2\x80\x99re up");
        snprintf(v->status_icon, sizeof v->status_icon, "alarm");
        v->mood = PET_MOOD_DROWSY;
        v->wake = true;
        v->sides = v->dots = false;
        v->cue = true;   /* the check button says I'm up */
        break;
    }
    case ST_SNOOZE: {
        int32_t left = app.snooze_until - app.now_s;
        if (left < 0) left = 0;
        snprintf(v->icon, sizeof v->icon, "cloudmoon");
        snprintf(v->title, sizeof v->title, "5 more minutes");
        v->title_big = true;
        /* Figma Morning · Snooze: a calm pill at the foot with when it rings again ("7:05") */
        v->below = BELOW_TIME;
        ui_fmt_time(v->status, sizeof v->status, app.snooze_until / 60);
        snprintf(v->status_icon, sizeof v->status_icon, "alarm");
        timed(v, (int)(left / 60), left, SNOOZE_S, PILL_CALM);
        v->pill_tone = PILL_CALM;
        v->mood = PET_MOOD_EXCITED;
        v->wake = true;
        v->sides = v->dots = false;
        break;
    }
    case ST_IM_UP:
        snprintf(v->icon, sizeof v->icon, "sun");
        snprintf(v->title, sizeof v->title, "You\xE2\x80\x99re up!");
        v->title_big = true;   /* Figma Morning · You're up!: Big, nothing under it */
        v->force_clip = PET_CLIP_CELEBRATE;
        next_from(v, -1);
        break;
    case ST_SCHOOL_OFF: {
        char e[8];
        ui_fmt_time(e, sizeof e, t->end);
        snprintf(v->icon, sizeof v->icon, "backpack");
        snprintf(v->title, sizeof v->title, "Off to school!");
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "Back at %s", e);
        snprintf(v->status_icon, sizeof v->status_icon, "house");
        v->force_clip = PET_CLIP_WAVE;
        say("school-off", "Bye! Have a great day!", 600000);
        next_from(v, -1);
        break;
    }
    case ST_SCHOOL: {
        /* quiet hours: Biscuit reading, nothing to tap */
        char e[8];
        ui_fmt_time(e, sizeof e, t->end);
        snprintf(v->icon, sizeof v->icon, "backpack");
        snprintf(v->title, sizeof v->title, "At school");
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "Back at %s", e);
        snprintf(v->status_icon, sizeof v->status_icon, "house");
        v->activity = PET_ACT_READING;
        next_from(v, -1);
        break;
    }
    case ST_WELCOME:
        snprintf(v->icon, sizeof v->icon, "house");
        snprintf(v->title, sizeof v->title, "Welcome home!");
        v->force_clip = PET_CLIP_ENCOURAGE;
        say("welcome", "How was school?", 600000);
        next_from(v, -1);
        break;
    case ST_BED_SOON: {
        int nx = n->upcoming[0];
        int32_t left = n->start[nx] * 60 - app.now_s;
        int mins = (int)((left + 59) / 60);
        snprintf(v->icon, sizeof v->icon, "moon");
        snprintf(v->title, sizeof v->title, "Bedtime soon");
        v->below = BELOW_TIME;
        snprintf(v->status, sizeof v->status, "%s", hr_min(len, sizeof len, mins));   /* before a thing: minutes only */
        snprintf(v->status_icon, sizeof v->status_icon, "timer");
        timed(v, mins, left, BED_SOON_S, PILL_CALM);
        v->mood = PET_MOOD_DROWSY;
        v->wake = true;   /* his bedroom */
        next_from(v, nx);
        break;
    }
    case ST_BEDTIME:
    case ST_DAY_OVER: {
        bool over = app.state == ST_DAY_OVER;
        if (hal_docked()) { night_clock(v); break; }   /* on its dock: the night clock, from Goodnight on */
        snprintf(v->icon, sizeof v->icon, "moon");
        snprintf(v->title, sizeof v->title, "Goodnight, %s!", p->child.name);
        v->title_big = true;
        alarm_pill(v);   /* the alarm for the morning (user, 2026-10-22), at the foot */
        v->mood = PET_MOOD_SLEEP;
        v->pet_dim = over ? 90 : 0;
        if (!over) snprintf(v->say, sizeof v->say, "See you tomorrow!");
        v->sides = v->dots = false;
        break;
    }
    case ST_SLEEPY: {
        if (hal_docked()) { night_clock(v); break; }
        int to_wake = n->wake - now_m;
        alarm_pill(v);
        /* "Still night" (Figma Morning · Still sleepy time, Wind down · Woke in the night), Big */
        snprintf(v->icon, sizeof v->icon, to_wake > 60 ? "cloudmoon" : "moon");
        snprintf(v->title, sizeof v->title, "Still night");
        v->title_big = true;
        if (to_wake > 60) v->pet_dim = 90;   /* picked up in the night */
        v->mood = PET_MOOD_SLEEP;
        v->sides = v->dots = false;
        break;
    }
    case ST_ALL_DONE:
    case ST_FREE_DAY:
    case ST_REST: {
        bool rest = app.state == ST_REST, all = app.state == ST_ALL_DONE;
        snprintf(v->icon, sizeof v->icon, rest ? "house" : all ? "party" : "sun");
        snprintf(v->title, sizeof v->title, rest ? "Cozy rest day" : all ? "All done!" : "A free day!");
        snprintf(v->status, sizeof v->status, rest ? "No plans today" : all ? "" : "Nothing planned today");   /* all done: "You did it!" is his to say, once */
        v->title_big = true;
        v->mood = all ? PET_MOOD_EXCITED : PET_MOOD_HAPPY;
        v->activity = rest ? PET_ACT_READING : all ? PET_ACT_NONE : PET_ACT_OUTSIDE;
        if (all) v->force_clip = PET_CLIP_CELEBRATE;
        /* Figma Quiet days: all done, his words beside him; a free or rest day has Games under him */
        if (all) snprintf(v->say, sizeof v->say, "You did it, %s!", p->child.name);
        else v->bottom = BOTTOM_GAMES;
        break;
    }
    default:
        break;
    }
    if (app.say[0] && app.state != ST_DONE && !v->say[0] && (int32_t)(now_ms() - app.say_until) < 0) snprintf(v->say, sizeof v->say, "%s", app.say);
    if (p->child.picture) younger_view(v);
}

/* ================================================================ the clock */
static void request_plan(void)
{
    app.fetching = true;
    app.requested = true;
    app.last_fetch = now_ms();
    hal_request_day();
}

static void speak_state(state_t to)
{
    if (!app.plan->child.picture) return;
    char line[96];
    const day_task_t *t = app.focus >= 0 ? &app.plan->tasks[app.focus] : NULL;
    switch (to) {
    case ST_BEDTIME: hal_speak("Time for bed. Goodnight!"); break;
    case ST_EVENT_PREP: snprintf(line, sizeof line, "Time to get ready for %s!", t->title); hal_speak(line); break;
    case ST_EVENT: snprintf(line, sizeof line, "Time for %s. Have fun!", t->title); hal_speak(line); break;
    case ST_TASK:
        if (t->system == SYS_WAKE) hal_speak("Good morning!");
        else { snprintf(line, sizeof line, "Time for %s!", t->title); hal_speak(line); }
        break;
    case ST_WAIT_START: snprintf(line, sizeof line, "%s is waiting. Press the button to start.", t->title); hal_speak(line); break;
    case ST_DONE: hal_speak("Yay!"); break;
    default: break;
    }
}

static void read_out(void)
{
    char line[128];
    const day_task_t *t = app.focus >= 0 ? &app.plan->tasks[app.focus] : NULL;
    if (!t) return;
    int st = steps_first_left(app.focus);
    if (app.state == ST_EVENT_PREP && st >= 0) snprintf(line, sizeof line, "Get ready for %s. Next step: %s", t->title, t->steps[st].text);
    else if (app.state == ST_EVENT) snprintf(line, sizeof line, "Have fun at %s!", t->title);
    else if (st >= 0) snprintf(line, sizeof line, "%s. Next step: %s", t->title, t->steps[st].text);
    else snprintf(line, sizeof line, "%s", t->title);
    hal_speak(line);
}

/* Free time a grown-up gave (the day already makes room for it): the first time it's on, MyToki
 * comes home and Biscuit says so (read out in picture view), with the chime. Once per gift. */
static void free_time_gift(void)
{
    const int now_m = app.now_s / 60;
    for (int i = 0; i < app.plan->nfree; i++) {
        const char *id = app.plan->free[i].id;
        if (now_m < app.plan->free[i].start || now_m >= app.plan->free[i].end || !strcmp(id, app.gift_seen)) continue;
        snprintf(app.gift_seen, sizeof app.gift_seen, "%s", id);
        char line[48], key[48], len[24];
        /* Figma Free time · Given by a grown-up: "15 more minutes!" (the younger child: "More play time!") */
        int mins = app.plan->free[i].end - app.plan->free[i].start;
        if (app.plan->child.picture) snprintf(line, sizeof line, "More play time!");
        else if (mins < 60) snprintf(line, sizeof line, "%d more minutes!", mins);
        else snprintf(line, sizeof line, "%s more!", hr_min(len, sizeof len, mins));
        snprintf(key, sizeof key, "free:%.40s", id);
        screen_wake();
        if (schedule_is_open()) overlays_close_all();
        go_page(1, true);
        app.free_pet_view = true;    /* Biscuit says it, Games under him */
        app.pet_view_at = 0;
        say(key, line, SAY_MS);
        if (app.plan->child.picture) hal_speak(line);
        hal_play(HAL_SOUND_CHIME);
        return;
    }
}

/* A grown-up's "Ring MyToki now" (the plan's child.alarm_test): the first time a day brings a new
 * one, and only if it was asked in the last two minutes (a late one, or one from before a restart,
 * never rings), MyToki lights up and plays the alarm's phrase over whatever it is showing, with
 * Biscuit saying "Ring ring!" at home, for half a minute or until the button or a touch. It is a
 * ping, not the alarm: no sleeping, no "You're up!" (user, 2026-10-22). */
static void alarm_test_check(const day_plan_t *p, int32_t now_s)
{
    const char *t = p->child.alarm_test;
    if (!t[0] || !strcmp(t, app.test_seen)) return;
    snprintf(app.test_seen, sizeof app.test_seen, "%s", t);
    hal_store_set("alarm_test", t);
    int y, mo, d, h, mi, sec;
    if (sscanf(t, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6) return;
    int32_t ago = now_s - (h * 3600 + mi * 60 + sec);
    if (y != app.t.year || mo != app.t.month || d != app.t.day || ago < -60 || ago > 120) return;
    app.pinging = true;
    app.ping_ms = app.ping_next_ms = now_ms();
    screen_wake();
    controls_close();
    if (app.page == 1 && !play_is_open() && !overlays_any_open()) pet_react(home_pet(), PET_CLIP_WAVE);
}

static void ping_stop(void)
{
    app.pinging = false;
    app.say[0] = 0;
    app.say_key[0] = 0;
}

static void on_state_change(state_t from, state_t to)
{
    /* something new to see (it goes off again if still put down). Not from one night screen to the
     * next (Goodnight's end, midnight): that lit a dark bedroom for ten seconds with nothing new. */
    bool night_on = (from == ST_BEDTIME || from == ST_DAY_OVER || from == ST_SLEEPY) && (to == ST_DAY_OVER || to == ST_SLEEPY);
    if (!night_on) screen_wake();
    speak_state(to);
    app.say[0] = 0; /* a new screen: Biscuit says something new, or nothing */
    if (to == ST_BEDTIME) hal_play(HAL_SOUND_BEDTIME);
    if (to == ST_ALARM) app.alarm_next_ms = app.alarm_ring_ms = now_ms();   /* the loop starts soft (tick) */
    if (to == ST_WELCOME || to == ST_SCHOOL_OFF) hal_play(HAL_SOUND_START);
    if (to == ST_BED_SOON) { hal_play(HAL_SOUND_SOON); pet_react(home_pet(), PET_CLIP_SLEEPY); }   /* a yawn */
    if (to == ST_FREE || to == ST_ALL_DONE) app.free_act = pet_pick_free_time_activity();
    /* a little joy on the day's wins */
    if (to == ST_DONE) home_celebrate(HOME_FX_DONE);
    if (from != ST_NONE && (to == ST_EVENT_READY || to == ST_ALL_DONE)) home_celebrate(HOME_FX_BIG);
    if (to == ST_IM_UP || to == ST_WELCOME) home_celebrate(HOME_FX_SPARKLE);
}

/* The panel: dim at night, darker on the dock, the sunrise over the alarm's first minute (full at school). */
static void brightness(void)
{
    if (app.screen_off) return;
    uint8_t b = 60;   /* full was too bright (user, 2026-10-20); 80 to 60 for the battery (2026-10-23): an OLED's draw is what's lit */
    /* the pull-down shows the child's level as it is, never dimmed for the night, so they can see
     * what they're setting (user, 2026-10-21); closed, the night dims again from there */
    if (!controls_is_open()) switch (app.state) {
    case ST_SLEEPY: case ST_DAY_OVER: b = hal_docked() ? 20 : 35; break;
    case ST_BEDTIME: b = 50; break;
    /* still asleep while the alarm rings or snoozes: the screen stays dim until he's up */
    case ST_ALARM: case ST_SNOOZE: b = hal_docked() ? 20 : 35; break;
    case ST_BED_SOON: b = 65; break;
    default: break;
    }
    /* nobody has touched it or seen anything new for 15 s: down to 70% until they do */
    uint32_t seen = (int32_t)(app.touch_ms - app.awake_ms) > 0 ? app.touch_ms : app.awake_ms;
    if (!controls_is_open() && now_ms() - seen > DIM_AFTER_MS) b = (uint8_t)(b * 7 / 10);
    b = (uint8_t)(b * app.user_bright / 100);   /* the pull-down's slider: night still dims from there */
    if (b < 5) b = 5;
    /* fade to it, a step a tick (about two seconds from dim to full), so waking up brightens; back up
     * from the untouched dim quicker */
    if (b == app.brightness) return;
    int d = (int)b - (int)app.brightness, step = d > 0 ? 16 : 8;
    if (!app.brightness) app.brightness = b;   /* the very first screen: no fade from black */
    else app.brightness = (uint8_t)(app.brightness + (d > step ? step : d < -step ? -step : d));
    hal_set_brightness(app.brightness);
}

/* The younger child's Sky (the chip at the top of their screens) is what they are doing now: the
 * task's own picture (the wake-up's sun at the alarm, School's, an event's), free time's kite, the
 * bedtime routine's as bedtime nears. With nothing on, the sun by day and the moon from 7 pm and
 * through the night. */
static const char *sky_icon(void)
{
    const day_plan_t *p = app.plan;
    const logic_now_t *n = &app.now;
    bool night = app.t.hour >= 19 || app.state == ST_SLEEPY || app.state == ST_BEDTIME || app.state == ST_DAY_OVER;
    if (!app.have_plan) return night ? "moon" : "sun";
    switch (app.state) {
    case ST_FREE: case ST_FREE_DAY:
        return "kite";
    case ST_BED_SOON:
        if (n->nupcoming && p->tasks[n->upcoming[0]].icon[0]) return picture_icon(p->tasks[n->upcoming[0]].icon, p->tasks[n->upcoming[0]].title);
        break;
    case ST_SLEEPY: case ST_DAY_OVER: case ST_WAITING: case ST_WELCOME: case ST_ALL_DONE: case ST_REST:
        break;   /* nothing on now */
    default:
        if (app.focus >= 0 && p->tasks[app.focus].icon[0]) return picture_icon(p->tasks[app.focus].icon, p->tasks[app.focus].title);
        break;
    }
    return night ? "moon" : "sun";
}

/* ================================================================ a new day with no new plan */
/* Midnight comes and the server can't be reached (no Wi-Fi overnight, the server down, a weekend
 * away): the day MyToki has is yesterday's. It used to carry on as it was, yesterday's ticks still
 * ticked and the morning already answered (audit, 2026-12-17). Now it is carried on as today's,
 * clean: nothing done, nothing started, no free time given, and the wake-up and the alarm the plan
 * gave for "tomorrow" (child.next_wake, next_alarm). The rows themselves are yesterday's, the best
 * guess there is until the real day arrives and replaces all of it. A day kept from before a restart
 * is taken the same way, up to KEPT_DAYS old (it used to be refused unless it was today's, which left
 * "No internet" and no alarm). */
#define KEPT_DAYS 7

/* days since 1970 for "YYYY-MM-DD", to tell how old a day is */
static int32_t date_days(const char *d)
{
    int y, m, dd;
    if (sscanf(d, "%d-%d-%d", &y, &m, &dd) != 3 || m < 1 || m > 12) return 0;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + dd - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void roll_plan(day_plan_t *p, const char *today)
{
    int16_t wake = p->child.next_wake >= 0 ? p->child.next_wake : p->child.wake;
    for (int i = 0; i < p->ntasks; i++) {
        day_task_t *t = &p->tasks[i];
        t->done_at = -1;
        t->started_at = -1;
        t->start = t->plan_start;
        t->end = t->plan_end;
        if (t->system == SYS_WAKE && wake >= 0 && wake != t->plan_start) {
            int16_t len = (int16_t)(t->plan_end - t->plan_start);   /* the row keeps its length */
            t->start = t->plan_start = wake;
            t->end = t->plan_end = (int16_t)(wake + len);
        }
    }
    day_sort(p);
    for (int i = 0; i < p->nchores; i++) p->chores[i].done = false;
    p->nfree = 0;
    p->rest_day = false;
    if (wake >= 0) p->child.wake = wake;
    p->child.alarm = p->child.next_alarm;
    snprintf(p->date, sizeof p->date, "%s", today);
}

/* The plan in hand is an older day's: carried on as today's, and what the child did then forgotten. */
static void new_day_without_plan(void)
{
    roll_plan(app.plan, app.today);
    app.rolled = true;
    memset(app.ticks, 0, sizeof app.ticks);
    for (int i = 0; i < DAY_MAX_CHORES; i++) app.chore_at[i] = -1;
    app.steps_peek = app.auto_next = -1;
    app.done_task = app.done_next = -1;
    app.ready_task = -1;
    app.alarm_ack = app.welcome_ack = false;
    app.snoozes = 0;
    app.snooze_until = 0;
    app.imup_until = 0;
    app.up_s = -1;
    app.sync_hold_s = app.reapply_until_s = 0;
    app.last_now_s = app.now_s;   /* midnight is not the clock jumping back */
    app.school_task = -1;
    for (int i = 0; i < app.plan->ntasks; i++) if (app.plan->tasks[i].system == SYS_SCHOOL) { app.school_task = i; break; }
    save_progress();
}

static void tick(lv_timer_t *timer)
{
    (void)timer;
    hal_time_now(&app.t);
    snprintf(app.today, sizeof app.today, "%04d-%02d-%02d", app.t.year, app.t.month, app.t.day);
    app.now_s = app.t.hour * 3600 + app.t.minute * 60 + app.t.second;
    ui_set_clock(app.now_s / 60);
    if (app.now_s / 60 != app.shift_min) { app.shift_min = app.now_s / 60; pixel_shift(false); }

    if (app.hello_until && (int32_t)(now_ms() - app.hello_until) >= 0) {
        app.hello_until = 0;
        system_show(SYS_SCREEN_NONE, NULL, NULL);
    }
    if (!app.have_plan) {
        if (!app.fetching && (int32_t)(now_ms() - app.retry_at) >= 0) on_retry(0);
        return;
    }
    if (app.t.year >= 2024 && app.plan->date[0] && strcmp(app.plan->date, app.today) < 0) new_day_without_plan();
    /* something done here has not reached the server: it stands until it has, and SYNC_GRACE_S more
     * (the day that comes back first may have been built before it landed); then the plan is laid
     * over once more, so what a grown-up changed meanwhile shows */
    if (hal_unsent() > 0) {
        app.sync_hold_s = app.now_s + SYNC_GRACE_S;
        if (app.reapply_until_s < app.sync_hold_s + REFRESH_MS / 1000 * 2) app.reapply_until_s = app.sync_hold_s + REFRESH_MS / 1000 * 2;
    }
    /* the clock jumped back (a simulator jump, or a correction). A moment already answered comes
     * round again only if the clock is now before it: back before wake-up, the morning starts over;
     * back before school ends, Welcome home is still to come. A correction of a few minutes after
     * "I'm up" must not ring the alarm a second time (it did: any jump over a minute started the
     * morning over, whatever the time; untouched-day checks, 2026-12-02). */
    if (app.now_s < app.last_now_s - 60) {
        bool changed = false;
        app.sync_hold_s = app.reapply_until_s = 0;   /* they are times of the day: not past a jump back */
        if (app.now_s < (int32_t)app.now.wake * 60 && (app.alarm_ack || app.snoozes || app.snooze_until || app.imup_until)) {
            app.alarm_ack = false;
            app.snoozes = 0;
            app.snooze_until = 0;
            app.imup_until = 0;
            if (app.up_s >= 0) {
                int w = logic_morning_wake(app.plan, NULL);
                if (w >= 0) app.plan->tasks[w].started_at = -1;
                app.up_s = -1;
            }
            changed = true;
        }
        if (app.welcome_ack && app.school_task >= 0 && app.now_s < (int32_t)app.plan->tasks[app.school_task].end * 60) {
            app.welcome_ack = false;
            changed = true;
        }
        if (changed) save_progress();
    }
    app.last_now_s = app.now_s;
    /* the battery: a nudge at 10% and again at 5%, gone as soon as it's on the dock */
    int bat = hal_battery();
    controls_battery(bat, hal_charging());   /* the pull-down, if it's open */
    if (hal_docked() || hal_charging() || bat > 10) {
        if (battery_is_open()) battery_close();
        if (bat > 10) app.battery_shown = 0;
    } else {
        int step = bat <= 5 ? 5 : 10;
        if (app.battery_shown != step) { app.battery_shown = step; battery_open(bat); }
    }
    /* a new day, or time to look for changes (at most once a minute, in case the clock and the plan disagree) */
    if (!app.fetching && now_ms() - app.last_fetch > app.refresh_ms) request_plan();

    morning_follow();
    logic_now(app.plan, app.now_s, &app.now);
    /* a whole-task checklist finished a moment ago, and nothing unticked: it's done, the next thing starts */
    if (app.auto_next >= 0 && (int32_t)(now_ms() - app.auto_next_at) >= 0) {
        int f = app.auto_next;
        app.auto_next = -1;
        if (steps_all(f) && app.plan->tasks[f].done_at < 0 && app.now.current == f && app.done_task < 0) {
            finish_task(f);
            app.steps_peek = -1;
            hal_play(HAL_SOUND_DONE);
            start_next_now();
        }
    }
    app.state = derive();
    ui_set_sky(sky_icon());   /* before a state change opens anything that shows it */
    if (app.state != app.last_state) {
        on_state_change(app.last_state, app.state);
        app.last_state = app.state;
    }
    /* a new task starts */
    int cur = app.now.current;
    if (cur != app.last_current) {
        if (cur >= 0 && app.last_current != -2 && app.state == ST_TASK) hal_play(HAL_SOUND_START);
        app.last_current = cur;
    }
    /* a new free-time window */
    if (app.state == ST_FREE) {
        int32_t win = app.now_s - (app.now.free_total - app.now.free_remaining);
        if (labs(win - app.free_window) > 90) {
            app.free_window = win;
            app.free_pet_view = false;
            app.pet_view_at = 0;
            app.reminded = false;
            app.free_act = pet_pick_free_time_activity();
            home_wheel_reset();
        }
        if (app.pet_view_at && (int32_t)(now_ms() - app.pet_view_at) >= 0) { app.pet_view_at = 0; app.free_pet_view = true; }
        /* once per window, five minutes before the next thing */
        if (!app.reminded && app.now.free_remaining <= GET_READY_S && app.now.free_total > GET_READY_S && app.now.nupcoming) {
            app.reminded = true;
            if (!play_is_open()) {
                const day_task_t *nx = &app.plan->tasks[app.now.upcoming[0]];
                char at[8];
                ui_fmt_time(at, sizeof at, nx->event_start >= 0 ? nx->event_start : app.now.start[app.now.upcoming[0]]);
                reminder_open(nx->icon, nx->title, at, app.now.free_remaining, app.plan->child.picture);
            }
        }
    }
    free_time_gift();   /* after the new window's reset above, so Biscuit's room stays */
    if (play_is_open()) {
        /* free time: what is left of it. A free or rest day: what is left of this hour of play (it
         * used to be 0, so Games on those days said "See you later!" at once; audit, 2026-12-17) */
        int32_t left = 0;
        if (app.state == ST_FREE) left = app.now.free_remaining - GET_READY_S;
        else if (app.state == ST_FREE_DAY || app.state == ST_REST) {
            left = app.play_until_s - app.now_s;
            if (left > 3600) left = 0;   /* the clock went past midnight or jumped back */
        }
        play_set_time_left(left);
    }
    if (reminder_is_open()) reminder_update(app.now.free_remaining);

    /* the alarm's phrase on a loop while it rings, soft at first, for half an hour after wake-up at most */
    if (app.state == ST_ALARM && (int32_t)(now_ms() - app.alarm_next_ms) >= 0 && app.now_s < (int32_t)app.now.wake * 60 + ALARM_RING_S) {
        uint32_t in = now_ms() - app.alarm_ring_ms;
        hal_play(in < ALARM_SOFT_MS ? HAL_SOUND_ALARM_SOFT : in < 2 * ALARM_SOFT_MS ? HAL_SOUND_ALARM_MID : HAL_SOUND_ALARM);
        app.alarm_next_ms += ALARM_LOOP_MS;
        if ((int32_t)(now_ms() - app.alarm_next_ms) >= 0) app.alarm_next_ms = now_ms() + ALARM_LOOP_MS;   /* after a stall: no catching up */
    }
    /* "Ring MyToki now": the phrase every 2 s, at full, for half a minute */
    if (app.pinging) {
        if (now_ms() - app.ping_ms >= PING_FOR_MS) ping_stop();
        else if ((int32_t)(now_ms() - app.ping_next_ms) >= 0) {
            hal_play(HAL_SOUND_ALARM);
            say(NULL, "Ring ring!", ALARM_LOOP_MS + 500);
            app.ping_next_ms = now_ms() + ALARM_LOOP_MS;
        }
    }
    brightness();
    hal_set_night(app.state == ST_SLEEPY || app.state == ST_DAY_OVER);
    bool locked = app.state == ST_SLEEPY || app.state == ST_DAY_OVER || app.state == ST_ALARM || app.state == ST_SNOOZE
               || app.state == ST_IM_UP || app.state == ST_SCHOOL_OFF || app.state == ST_SCHOOL;
    set_night_lock(locked, app.state == ST_BEDTIME);

    home_view_t v;
    build_view(&v);
    /* the side buttons and the page dots show only when they work: with the pages locked (asleep, the
     * alarm, "You're up!", school) there is nowhere to go, so they are gone, not greyed or dead */
    if (app.night_lock) v.sides = v.dots = false;
    home_render(&v);
    if (app.fresh) { pet_skip_intro(home_pet()); app.fresh = false; }
    app.pet_rest = v.mid != MID_PET || play_is_open() || overlay_covering();
    /* a turn that was cut short never lands: don't leave the pet held */
    if (app.gliding && !lv_anim_get(app.carousel, carousel_x)) app.gliding = app.turning = false;
    if (app.turning && !app.gliding && !lv_obj_is_scrolling(app.carousel)) app.turning = false;
    pet_set_paused(home_pet(), app.turning || app.page != 1 || app.pet_rest);
    chores_page_visible(app.page == 2);
    rewards_page_render(app.plan, available_stars(), app.plan->child.picture);
    chores_page_render(app.plan, app.now_s / 60, app.plan->child.picture);
    if (others_is_open()) others_refresh(app.plan, &app.now, app.now_s);

    /* left on a side page: drift back home */
    if (lv_display_get_inactive_time(NULL) > IDLE_HOME_MS) {
        if (app.page != 1) go_page(1, true);
        if (schedule_is_open() || others_is_open()) overlays_close_idle();
    }
}

/* a page asks for the screen to be drawn again now (a held-back change is ready) */
static void render_now(void) { if (app.have_plan) tick(NULL); }

/* ================================================================ entry points */
/* ================================================================ the pull-down */
/* The child's brightness and sound, kept across restarts ("bright", "volume"). */
#define VOLUME_START 34      /* a new MyToki's level: what 55 was on the old, quieter scale */
#define VOLUME_STEP_UP 21    /* how much louder the same slider level became (half a dB a step) */
static void controls_get(controls_values_t *v)
{
    v->battery = hal_battery();
    v->charging = hal_charging();
    v->brightness = app.user_bright;
    v->volume = app.volume;
}

/* The app shows the level too: tell the server what it is now. */
static void volume_tell(void)
{
    char json[64];
    snprintf(json, sizeof json, "{\"type\":\"volume\",\"value\":%d}", app.volume);
    hal_send(json);
}

static void controls_changed(const controls_values_t *v, bool done)
{
    if (v->brightness != app.user_bright) {
        app.user_bright = (uint8_t)v->brightness;
        app.brightness = 0;   /* straight there, no fade: the finger is on it */
        brightness();
    }
    static int heard = -1;   /* the sound level last played back */
    if (v->volume != app.volume) {
        app.volume = (uint8_t)v->volume;
        hal_set_volume(app.volume);
    }
    if (!done) return;
    char t[8];
    snprintf(t, sizeof t, "%d", app.user_bright);
    hal_store_set("bright", t);
    snprintf(t, sizeof t, "%d", app.volume);
    hal_store_set("volume", t);
    if (heard != app.volume) {
        heard = app.volume;
        hal_play(HAL_SOUND_TICK);   /* how loud it is now */
        volume_tell();
    }
}

/* A grown-up set the sound level in the app (the plan's child.volume, stamped child.volume_set): it
 * is applied once, when the stamp is new, so the child's own slider is free to change it after. */
static void volume_from_plan(const day_plan_t *p)
{
    const char *t = p->child.volume_set;
    if (!t[0] || p->child.volume < 0 || !strcmp(t, app.volume_seen)) return;
    snprintf(app.volume_seen, sizeof app.volume_seen, "%s", t);
    hal_store_set("volume_set", t);
    int v = p->child.volume > 100 ? 100 : p->child.volume;
    if (v == app.volume) return;
    app.volume = (uint8_t)v;
    hal_set_volume(app.volume);
    char n[8];
    snprintf(n, sizeof n, "%d", app.volume);
    hal_store_set("volume", n);
    hal_play(HAL_SOUND_TICK);
}

/* Opened, the screen goes straight to the child's level (no night dimming); closed, it fades back. */
static void controls_shown(bool open)
{
    if (open) app.brightness = 0;
    brightness();
}

static void controls_start(void)
{
    char t[8];
    int b = 100, v = VOLUME_START;
    if (hal_store_get("bright", t, sizeof t)) b = atoi(t);
    bool kept = hal_store_get("volume", t, sizeof t);
    if (kept) v = atoi(t);
    /* Until 2026-12-02 the speaker played at about a third of what it can do, whatever the slider
     * said. Now the top of the slider is the speaker's all, 21 steps (10.5 dB) louder than before:
     * a level chosen on the old scale moves down by as much once, so nothing gets louder until
     * someone turns it up ("volume_scale" = 2 once done). */
    bool moved = !hal_store_get("volume_scale", t, sizeof t) || atoi(t) < 2;
    if (moved) {
        if (kept) v = v > VOLUME_STEP_UP ? v - VOLUME_STEP_UP : v > 0 ? 1 : 0;
        hal_store_set("volume_scale", "2");
    }
    app.user_bright = (uint8_t)(b < CONTROLS_BRIGHT_MIN ? CONTROLS_BRIGHT_MIN : b > 100 ? 100 : b);
    app.volume = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
    hal_set_volume(app.volume);
    if (moved) {
        snprintf(t, sizeof t, "%d", app.volume);
        hal_store_set("volume", t);
        volume_tell();   /* the app learns where this MyToki stands */
    }
    hal_store_get("volume_set", app.volume_seen, sizeof app.volume_seen);
    controls_init(controls_get, controls_changed, controls_shown);
    swipe_set_pull(controls_pull);
}

void mytoki_start(void)
{
    memset(&app, 0, sizeof app);
    app.plan = lv_malloc_zeroed(sizeof(day_plan_t));
    app.done_task = -1;
    app.ready_task = -1;
    app.auto_next = -1;
    app.last_current = -2;
    app.refresh_ms = REFRESH_MS;
    app.retry_ms = OFFLINE_RETRY_MS;
    app.page = 1;
    app.free_window = -100000;
    hal_store_get("alarm_test", app.test_seen, sizeof app.test_seen);   /* rung (or too late) before a restart */

    swipe_init();
    screen_init();
    schedule_set_on_now(on_sched_now);
    swipe_set_base(on_base_swipe);
    swipe_set_drag(on_base_drag);
    controls_start();
    ui_set_render(render_now);
    pet_set_on_land(on_land_sparks, NULL);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, COL(C_INK), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    /* under the screen: the sliver the burn-in shift uncovers at the edge */
    lv_obj_set_style_bg_color(lv_layer_bottom(), COL(C_INK), 0);
    lv_obj_set_style_bg_opa(lv_layer_bottom(), LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    /* The top layer, where every overlay lives, must never scroll either. It could: a finger dragged
     * on an overlay passed its scroll up to the layer, which then sat half a screen down, and the
     * next overlay (the games, My buddy) opened with its top in the middle of the display and Home
     * showing above it (seen on the boards since 2026-10-20; Amira's, 2026-12-02). */
    lv_obj_remove_flag(lv_layer_top(), LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_scroll_to(lv_layer_top(), 0, 0, LV_ANIM_OFF);

    app.carousel = ui_box(scr);
    lv_obj_set_size(app.carousel, SCREEN_W, SCREEN_H);
    if (UI_DEPTH) {   /* black between the pages while they turn */
        lv_obj_set_style_bg_color(app.carousel, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(app.carousel, LV_OPA_COVER, 0);
    }
    /* clickable, so a drag that starts on an empty part of a page still moves the pages */
    lv_obj_add_flag(app.carousel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ONE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(app.carousel, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(app.carousel, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(app.carousel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(app.carousel, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_flex_flow(app.carousel, LV_FLEX_FLOW_ROW);
    lv_obj_add_event_cb(app.carousel, on_scroll_end, LV_EVENT_SCROLL_END, NULL);
    lv_obj_add_event_cb(app.carousel, carousel_depth, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(app.carousel, carousel_drawer, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(app.carousel, on_scrolling, LV_EVENT_SCROLL, NULL);
    lv_obj_t **pages[3] = { &app.pg_rewards, &app.pg_home, &app.pg_chores };
    for (int i = 0; i < 3; i++) {
        *pages[i] = ui_box(app.carousel);
        lv_obj_set_size(*pages[i], SCREEN_W, SCREEN_H);
        lv_obj_add_flag(*pages[i], LV_OBJ_FLAG_SNAPPABLE);
        /* for the pyramid: scaled about its middle, clipped to its circle while it moves */
        lv_obj_set_style_transform_pivot_x(*pages[i], lv_pct(50), 0);
        lv_obj_set_style_transform_pivot_y(*pages[i], lv_pct(50), 0);
        /* (not on the board, UI_DEPTH 0: its screen is round already, and a page's ground drawn as a
         * circle is a masked fill of the whole screen in every frame, about 29 ms of Home's 61 ms
         * on the board, measured 2026-12-04) */
        if (UI_DEPTH) {
            lv_obj_set_style_radius(*pages[i], LV_RADIUS_CIRCLE, 0);
            /* each page a round screen of its own, on black: its ground is the screen's colour, so as the
             * pages turn each reads as a disc and what its edge cuts is cut as the glass cuts it (on a
             * clear ground the lists looked chopped in mid-air; user, 2026-12-08) */
            lv_obj_set_style_bg_color(*pages[i], COL(C_SCREEN), 0);
            lv_obj_set_style_bg_opa(*pages[i], LV_OPA_COVER, 0);
        }
    }
    overlay_set_backdrop(app.pg_home);   /* the schedule sheet lifts off Home */
    drawer_create(scr, app.pg_home);     /* the hill and the page dots: over the pages, and still while they turn */
    rewards_page_create(app.pg_rewards, on_reward_tap);
    home_create(app.pg_home, on_home);
    chores_page_create(app.pg_chores, on_chore);
    go_page(1, false);

    {
        /* Figma Connection · Loading: "Hello, Amira!" once Biscuit has met her, with the clock (and the
         * younger child's Sky) as on every screen: which age is kept from the last day */
        char known[40], hello[56] = "";
        if (hal_store_get("name", known, sizeof known) && known[0]) snprintf(hello, sizeof hello, "Hello, %s!", known);
        if (hal_store_get("picture", known, sizeof known)) ui_set_picture(known[0] == '1');
        hal_time_now(&app.t);
        if (app.t.year >= 2024) ui_set_clock(app.t.hour * 60 + app.t.minute);
        ui_set_sky(app.t.hour >= 19 || app.t.hour < 6 ? "moon" : "sun");
        system_show(SYS_SCREEN_LOADING, hello[0] ? hello : NULL, NULL);
    }
    app.tick_timer = lv_timer_create(tick, TICK_MS, NULL);
    request_plan();
}

/* cached: the day kept from before a restart (the server can't be reached yet), taken only if there
 * is no day yet and it is today's or one of the last KEPT_DAYS */
static void take_day(const char *json, size_t len, bool cached)
{
    hal_time_now(&app.t);
    int32_t now_s = app.t.hour * 3600 + app.t.minute * 60 + app.t.second;
    /* the same day as last time (most refreshes): nothing to redo, unless something done here is
     * still in (or just past) its grace, when the plan has to be laid over again */
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < len; i++) hash = (hash ^ (uint8_t)json[i]) * 16777619u;
    if (app.have_plan && hash == app.plan_hash && now_s > app.reapply_until_s) return;
    app.plan_hash = hash;
    ui_set_clock(app.t.hour * 60 + app.t.minute);   /* screens that open with the plan show the time too */
    day_plan_t *p = lv_malloc(sizeof(day_plan_t));
    if (!p) return;
    if (!day_parse(json, len, p)) {
        lv_free(p);
        if (!app.have_plan && !cached) system_show(SYS_SCREEN_ERROR, "The day plan from the server could not be read.", on_retry);
        return;
    }
    /* how old the day is by this clock: 0 today's; more, an older one to carry on as today's (roll_plan) */
    char today[11];
    snprintf(today, sizeof today, "%04d-%02d-%02d", app.t.year, app.t.month, app.t.day);
    int age = p->date[0] && app.t.year >= 2024 ? (int)(date_days(today) - date_days(p->date)) : 0;
    if (cached && (app.have_plan || age < 0 || age > KEPT_DAYS)) { lv_free(p); return; }
    if (!p->date[0]) snprintf(p->date, sizeof p->date, "%s", app.today);
    app.rolled = age > 0;
    if (app.rolled) roll_plan(p, today);
#ifdef MYTOKI_NO_SCHOOL
    /* a test setting on the board (CONFIG_MYTOKI_NO_SCHOOL): the day runs as if there were no School */
    for (int i = 0; i < p->ntasks; ) {
        if (p->tasks[i].system != SYS_SCHOOL) { i++; continue; }
        memmove(&p->tasks[i], &p->tasks[i + 1], (size_t)(p->ntasks - i - 1) * sizeof p->tasks[0]);
        p->ntasks--;
    }
#endif
    /* keep step ticks and the "Done!" hold across a refresh */
    char done_id[40] = "";
    if (app.have_plan && app.done_task >= 0) snprintf(done_id, sizeof done_id, "%s", app.plan->tasks[app.done_task].id);
    apply_progress(p, now_s);
    lv_free(app.plan);
    app.plan = p;
    if (done_id[0]) app.done_task = day_task_index(p, done_id);
    bool first = !app.have_plan;
    app.have_plan = true;
    app.school_task = -1;
    for (int i = 0; i < p->ntasks; i++) if (p->tasks[i].system == SYS_SCHOOL) { app.school_task = i; break; }

    pet_set_personality(p->child.id);
    int head = pet_acc_by_name(p->child.outfit[0]), face = pet_acc_by_name(p->child.outfit[1]), neck = pet_acc_by_name(p->child.outfit[2]);
    char kept[32];
    if (hal_store_get("outfit", kept, sizeof kept)) {
        int h = -1, f = -1, n = -1;
        if (sscanf(kept, "%d,%d,%d", &h, &f, &n) == 3) {
            if (h == head && f == face && n == neck) hal_store_set("outfit", "");
            else if (kept[0]) { head = h; face = f; neck = n; }
        }
    }
    pet_set_outfit(head, face, neck);
    /* the child's character and colour; a choice made here stays until the plan has it */
    int ch = pet_char_by_id(p->child.character);
    if (ch < 0) ch = 0;   /* a character the device does not draw yet shows as Biscuit */
    int col = pet_colour_by_name(ch, p->child.color);
    if (hal_store_get("character", kept, sizeof kept)) {
        int c = -1, k = -1;
        if (sscanf(kept, "%d,%d", &c, &k) == 2) {
            if (c == ch && k == col) hal_store_set("character", "");
            else if (kept[0] && c >= 0 && c < PET_CHAR_COUNT) { ch = c; col = k; }
        }
    }
    pet_set_character(ch, col);
    snprintf(p->child.pet, sizeof p->child.pet, "%s", pet_chars[ch].name);
    home_set_wheel((const char (*)[20])p->wheel, p->nwheel);
    hal_store_set("name", p->child.name);
    hal_store_set("picture", p->child.picture ? "1" : "0");
    ui_set_picture(p->child.picture);
    if (system_showing() == SYS_SCREEN_PAIRING) {
        /* paired: Biscuit learns the child's name, then the day loads */
        char hello[48];
        snprintf(hello, sizeof hello, "Hi, %s!", p->child.name);
        system_show(SYS_SCREEN_NONE, NULL, NULL);
        system_show(SYS_SCREEN_LOADING, hello, NULL);
        app.hello_until = now_ms() + HELLO_MS;
        hal_play(HAL_SOUND_CHIME);
    } else if (system_showing() != SYS_SCREEN_NONE) system_show(SYS_SCREEN_NONE, NULL, NULL);
    if (first) { app.last_state = ST_NONE; app.fresh = true; }
    if (!cached) alarm_test_check(p, now_s);
    if (!cached) volume_from_plan(p);
    check_news(p);
    tick(NULL);
}

void mytoki_day_received(const char *json, size_t len)
{
    app.fetching = false;
    app.refresh_ms = REFRESH_MS;
    app.retry_ms = OFFLINE_RETRY_MS;
    take_day(json, len, false);
}

void mytoki_day_cached(const char *json, size_t len)
{
    if (!app.have_plan) take_day(json, len, true);
}

/* The four digits a grown-up types into the app; kept until the device is paired. */
static const char *pair_code(void)
{
    static char code[8];
    if (!code[0] && !hal_store_get("pair_code", code, sizeof code)) {
        uint32_t r = hal_random_u32() % 10000;
        snprintf(code, sizeof code, "%02u %02u", (unsigned)(r / 100), (unsigned)(r % 100));
        hal_store_set("pair_code", code);
    }
    return code;
}

void mytoki_day_failed(int reason)
{
    app.fetching = false;
    if (app.have_plan) {   /* keep going with what we have, and look again later */
        app.refresh_ms = app.refresh_ms * 2 > REFRESH_MAX_MS ? REFRESH_MAX_MS : app.refresh_ms * 2;
        return;
    }
    if (reason == 3) app.retry_ms = OFFLINE_RETRY_MS;   /* not paired: nothing was asked of the server */
    app.retry_at = now_ms() + app.retry_ms;
    app.retry_ms = app.retry_ms * 2 > OFFLINE_RETRY_MAX_MS ? OFFLINE_RETRY_MAX_MS : app.retry_ms * 2;
    if (reason == 3) { system_show(SYS_SCREEN_PAIRING, pair_code(), on_retry); return; }
    system_show(reason == 0 ? SYS_SCREEN_OFFLINE : SYS_SCREEN_ERROR,
                reason == 0 ? NULL : "The server did not answer.", on_retry);
}

/* ================================================================ the screen off when put down */
/* Completely still for 10 s at any angle (on a table, propped up), untouched, the screen goes off
 * (held in a hand, however steadily, it stays on: a hand trembles); picked up (turned and held there,
 * or lifted: a bump or a little jerk is not enough), the button or a touch brings it back, and that
 * touch or press does nothing else. The same everywhere:
 * plugged in or on the dock, while the alarm rings (it goes on ringing in the dark) and in Playtime
 * (the game waits) (user, 2026-10-23). Only without a motion sensor does it stay on. */
/* Burn-in: an OLED keeps a ghost of what stays in one place for hours (the clock, the pills, the
 * rim). The whole picture moves 3 px every minute round a small square (never under a finger), and
 * again each time the screen comes back on. Together with the screen going off when put down, no
 * pixel holds the same thing for long. */
#define SHIFT_PX 3
static const int8_t SHIFT[9][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } };

static void pixel_shift(bool now)
{
    if (!hal_oled() || app.screen_off) return;
    if (!now && now_ms() - app.touch_ms < 3000) return;   /* mid-touch: the next minute */
    app.shift = (app.shift + 1) % 9;
    int32_t x = SHIFT[app.shift][0] * SHIFT_PX, y = SHIFT[app.shift][1] * SHIFT_PX;
    lv_obj_set_pos(lv_screen_active(), x, y);
    lv_obj_set_pos(lv_layer_top(), x, y);
}

static bool may_sleep(void)
{
    if (!hal_screen_sleeps() && !app.sleep_test) return false;
    return motion_alive(now_ms());
}

static void screen_wake(void)
{
    app.awake_ms = now_ms();
    if (!app.screen_off) return;
    app.screen_off = false;
    app.idle_off = false;
    /* a finger on it lifts first (on_catcher); picked up, it's gone at once */
    lv_indev_t *in = lv_indev_active();
    if (!in || lv_indev_get_active_obj() != app.wake_catcher) ui_show(app.wake_catcher, false);
    pet_freeze_all(false);
    lv_timer_resume(lv_anim_get_timer());
    play_set_paused(false);   /* the game carries on from where it was, level as it's held now */
    ui_widget_timers_pause(false);
    home_pause(false);
    if (app.tick_timer) lv_timer_set_period(app.tick_timer, TICK_MS);
    pixel_shift(true);        /* it comes back a few pixels over: it redraws everything anyway */
    hal_screen(true);
    app.brightness = 0;   /* straight to the right brightness, no fade up */
    brightness();
}

static void screen_sleep(void)
{
    app.screen_off = true;
    controls_close();
    motion_mark();   /* which way up it was put down: turned from there, it wakes */
    ui_show(app.wake_catcher, true);
    lv_obj_move_foreground(app.wake_catcher);
    /* nothing to draw: Biscuit and the animations stand still (they carry on when it wakes), so the
     * chip can sleep between the clock's ticks */
    pet_freeze_all(true);
    lv_timer_pause(lv_anim_get_timer());
    play_set_paused(true);   /* a game waits in the dark: no snack lost, no round over */
    ui_widget_timers_pause(true);
    home_pause(true);
    if (app.tick_timer) lv_timer_set_period(app.tick_timer, DARK_TICK_MS);   /* nothing to show: the clock and the alarm once a second */
    hal_screen(false);
}

/* Off untouched while moving (user, 2026-10-23): in a pocket or a bag it never lies still, so after
 * 2 minutes with no touch or button press it goes off anyway, and then only the button or a touch
 * brings it back (moving is what it was doing). Put down after that, a pickup lights it again; a
 * pickup is a glance, so untouched it goes off again after 30 s. Something new (the next thing, free
 * time, the alarm, a ring) still lights it, for 10 s if nobody touches it. In a game it waits 5
 * minutes: the tilt games are played without a touch. */
static void screen_watch(void)
{
    uint32_t now = now_ms();
    if (app.screen_off) {
        if (app.idle_off && motion_rest_ms() >= SLEEP_MS) { app.idle_off = false; motion_mark(); }   /* put down since */
        if (!app.idle_off && motion_picked_up()) { app.pick_ms = now; screen_wake(); }
        else if (!may_sleep()) screen_wake();
        else if (lv_obj_get_index(app.wake_catcher) != (int32_t)lv_obj_get_child_count(lv_layer_top()) - 1)
            lv_obj_move_foreground(app.wake_catcher);   /* still over anything that opened meanwhile */
        return;
    }
    if (!may_sleep() || now - app.awake_ms < SLEEP_MS) return;
    bool rest = motion_rest_ms() >= SLEEP_MS && now - app.touch_ms >= SLEEP_MS;
    bool idle = now - app.touch_ms >= (play_in_game() ? GAME_IDLE_MS : IDLE_MS) && now - app.pick_ms >= GLANCE_MS;
    if (!rest && !idle) return;
    app.idle_off = !rest;
    screen_sleep();
}

static void on_catcher(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) screen_wake();
    else if ((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && !app.screen_off) ui_show(app.wake_catcher, false);
}

static void on_touch(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING || c == LV_EVENT_RELEASED) app.touch_ms = now_ms();
    if (c == LV_EVENT_PRESSED && app.pinging) ping_stop();   /* a touch quiets a ping too */
}

static void screen_init(void)
{
    app.wake_catcher = ui_box(lv_layer_top());
    lv_obj_set_size(app.wake_catcher, SCREEN_W, SCREEN_H);
    lv_obj_add_flag(app.wake_catcher, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(app.wake_catcher, on_catcher, LV_EVENT_ALL, NULL);
    ui_show(app.wake_catcher, false);
    for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i))
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) lv_indev_add_event_cb(i, on_touch, LV_EVENT_ALL, NULL);
}

void mytoki_motion(float ax, float ay, float az)
{
    motion_push(ax, ay, az, lv_tick_get());
    screen_watch();
}

/* What either button does first, whatever it is for: quiet "Ring MyToki now", light a dark screen,
 * put the pull-down away. True when that was all the press did. */
static bool button_first(void)
{
    app.touch_ms = now_ms();
    /* a button quiets "Ring MyToki now" (dark screen or not), and does nothing else */
    if (app.pinging) { ping_stop(); screen_wake(); tick(NULL); return true; }
    if (app.screen_off) { screen_wake(); return true; }   /* a press on a dark screen only lights it */
    if (controls_is_open()) { controls_close(); return true; }   /* the pull-down goes back up, nothing else */
    return !app.have_plan;
}

/* The Home button: back to the Home screen from anywhere, and nothing else. On Home already it does
 * nothing (in free time, from the wheel, it goes to Biscuit's room, which is Home there). */
void mytoki_button_home(void)
{
    if (button_first()) return;
    bool away = app.page != 1 || overlays_any_open() || play_is_open();
    bool to_room = app.state == ST_FREE && !app.free_pet_view;
    if (!away && !to_room) return;
    /* in a game: back to the games first; the next press is Home */
    if (play_is_open() && play_back()) { hal_play(HAL_SOUND_TICK); return; }
    if (play_is_open()) play_close();
    overlays_close_all();
    go_page(1, true);
    if (app.state == ST_FREE) { app.free_pet_view = true; app.pet_view_at = 0; }
    hal_play(HAL_SOUND_TICK);
    tick(NULL);
}

/* One button for both jobs (a handheld without a check button): Home when there is somewhere to come
 * home from, check otherwise. */
void mytoki_button_single(void)
{
    bool away = app.have_plan && !app.screen_off && !app.pinging && !controls_is_open()
             && (app.page != 1 || overlays_any_open() || play_is_open() || (app.state == ST_FREE && !app.free_pet_view));
    if (away) mytoki_button_home();
    else mytoki_button();
}

/* ---------------------------------------------------------------- hold to finish */
/* A task is finished by HOLDING the button, not by a press: one quick press, meant as "Home" or
 * made by accident, used to end it (user, 2026-12-08: "how come Amira accidentally keeps checking
 * Ayat off? She's not done yet"; her board has one button, which is "I did it" on Home). A press
 * shows "Hold to finish" with a ring that fills in HOLD_MS while the button stays down; let go
 * early and nothing happens, the words stay a moment. Starting a task, ticking a step or a chore
 * and answering a message stay a single press: none of those ends anything. */
#define HOLD_MS 800
#define HOLD_HINT_MS 1600
static struct { lv_obj_t *pill, *arc; lv_timer_t *away; int task; bool passed; } hold;

static void hold_arc(void *obj, int32_t v) { lv_arc_set_value(obj, v); }

static void hold_drop(void)
{
    if (hold.away) { lv_timer_delete(hold.away); hold.away = NULL; }
    if (hold.pill) { lv_anim_delete(hold.arc, hold_arc); lv_obj_delete(hold.pill); hold.pill = hold.arc = NULL; }
}

static void hold_away(lv_timer_t *t) { (void)t; hold.away = NULL; hold_drop(); }

static void hold_full(lv_anim_t *a)
{
    (void)a;
    int f = hold.task;
    hold_drop();
    if (app.state != ST_TASK || app.focus != f) return;   /* the task went by itself meanwhile */
    hold.passed = true;
    mytoki_button();
    hold.passed = false;
}

static void hold_begin(int task)
{
    hold_drop();
    hold.task = task;
    /* a black pill low on the screen: the ring filling round a tick, and the words */
    hold.pill = ui_box(lv_layer_top());
    lv_obj_set_size(hold.pill, 250, 64);
    lv_obj_align(hold.pill, LV_ALIGN_TOP_MID, 0, 292);
    ui_style_card(hold.pill, 0x000000, LV_RADIUS_CIRCLE, C_HILL_LINE, LV_OPA_COVER);
    lv_obj_set_style_border_width(hold.pill, 2, 0);
    hold.arc = lv_arc_create(hold.pill);
    lv_obj_set_size(hold.arc, 44, 44);
    lv_obj_align(hold.arc, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_remove_flag(hold.arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(hold.arc, NULL, LV_PART_KNOB);
    lv_arc_set_rotation(hold.arc, 270);
    lv_arc_set_bg_angles(hold.arc, 0, 360);
    lv_arc_set_range(hold.arc, 0, 100);
    lv_obj_set_style_arc_width(hold.arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(hold.arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(hold.arc, COL(C_CHIP), LV_PART_MAIN);
    lv_obj_set_style_arc_color(hold.arc, COL(C_ACTION), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(hold.arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(hold.arc, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(hold.arc, 0, 0);
    lv_arc_set_value(hold.arc, 0);
    lv_obj_center(ui_icon(hold.arc, "check", 20, C_ACTION));
    lv_obj_t *l = ui_label(hold.pill, F_LABEL, C_TEXT, "Hold to finish");
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 66, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, hold.arc);
    lv_anim_set_exec_cb(&a, hold_arc);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_duration(&a, HOLD_MS);
    lv_anim_set_completed_cb(&a, hold_full);
    lv_anim_start(&a);
    hal_play(HAL_SOUND_TICK);
}

/* The button came up. Before the ring was full: nothing is finished; the words stay a moment so the
 * child reads what to do. */
void mytoki_button_up(void)
{
    if (!hold.pill || hold.away) return;
    lv_anim_delete(hold.arc, hold_arc);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, hold.arc);
    lv_anim_set_exec_cb(&a, hold_arc);
    lv_anim_set_values(&a, lv_arc_get_value(hold.arc), 0);
    lv_anim_set_duration(&a, 180);
    lv_anim_start(&a);
    hold.away = lv_timer_create(hold_away, HOLD_HINT_MS, NULL);
    lv_timer_set_repeat_count(hold.away, 1);
    lv_timer_set_auto_delete(hold.away, false);
}

/* The check button: "I did it", for what is in front of the child. It never leaves a screen. */
void mytoki_button(void)
{
    if (button_first()) return;
    /* Playtime: it answers "See you later"; nothing in a game */
    if (play_is_open()) { play_button(); return; }
    /* a celebration that waits for it ("Press to go on") */
    if (overlays_ack()) { hal_play(HAL_SOUND_TICK); tick(NULL); return; }
    /* a list in front: it ticks the row on the line */
    if (others_is_open()) { others_check(); return; }
    if (overlays_any_open()) return;   /* a message or the day's sheet: nothing there to check */
    if (app.page == 2) {
        int c = chores_page_next(app.plan);
        if (c >= 0) on_chore(c);
        return;
    }
    if (app.page != 1) return;         /* the shop: asking is a tap on a price */
    const int f = app.focus;
    switch (app.state) {
    case ST_TASK: {
        day_task_t *t = &app.plan->tasks[f];
        if (t->fun) return;
        if (schedule_is_open()) overlays_close_all();
        go_page(1, true);
        if (t->nsteps && !steps_all(f)) {
            set_step(f, steps_for_button(f), true);
            break;
        }
        if (!hold.passed) { hold_begin(f); break; }   /* finishing takes a hold, not a press */
        app.steps_peek = -1;
        app.auto_next = -1;   /* pressed in the moment before it would have moved on by itself */
        /* finished: Biscuit cheers for 3 seconds, then it's marked done. Done early with a next task
         * that can move: 5 seconds, with the ring at the button, to start it now instead */
        app.done_task = f;
        app.done_press_s = app.now_s;
        app.done_saved = logic_minutes_left(&app.now, app.plan, f, app.now_s);
        app.done_next = -1;
        for (int k = 0; k < app.now.nupcoming; k++) {
            int nx = app.now.upcoming[k];
            if (nx == f) continue;
            if (logic_can_pull(app.plan, nx, app.now_s)) app.done_next = nx;
            break;
        }
        app.done_hold = app.done_saved > 0 && app.done_next >= 0 ? DONE_OFFER_MS : DONE_HOLD_MS;
        app.done_until = now_ms() + app.done_hold;
        hal_play(HAL_SOUND_DONE);
        break;
    }
    case ST_WAIT_START: {
        /* Start: its full time runs from this moment */
        day_task_t *t = &app.plan->tasks[f];
        if (schedule_is_open()) overlays_close_all();
        go_page(1, true);
        t->started_at = app.now_s;
        send("task_start", "task_id", t->id, 0);
        hal_play(HAL_SOUND_START);
        pet_react(home_pet(), PET_CLIP_ENCOURAGE);
        break;
    }
    case ST_DONE: {
        /* a press before the ring is gone: the next task starts now, the ones behind it move up */
        /* nothing is offered: a second press while he cheers takes the Done back (pressed by
         * accident: Noora ended her dinner that way, 2026-12-02). The task isn't marked done until the
         * cheer is over, so nothing has been sent. */
        if (app.done_next < 0 || !logic_can_pull(app.plan, app.done_next, app.now_s)) {
            app.done_task = -1;
            app.done_next = -1;
            hal_play(HAL_SOUND_TICK);
            break;
        }
        int nx = app.done_next;
        char id[40];
        snprintf(id, sizeof id, "%s", app.plan->tasks[nx].id);
        finish_task_at(app.done_task, app.done_press_s);
        app.done_task = -1;
        app.done_next = -1;
        logic_pull_forward(app.plan, nx, app.now_s);
        send("next_now", "task_id", id, 0);
        hal_play(HAL_SOUND_START);
        break;
    }
    case ST_EVENT_PREP: {
        day_task_t *t = &app.plan->tasks[f];
        if (!t->nsteps || steps_all(f)) return;
        go_page(1, true);
        set_step(f, steps_for_button(f), true);
        break;
    }
    case ST_ALARM:
    case ST_SNOOZE:
        /* I'm up: three seconds of cheering, then the day */
        app.imup_until = now_ms() + DONE_HOLD_MS;
        app.snooze_until = 0;
        hal_play(HAL_SOUND_DONE);
        break;
    case ST_WELCOME:
        app.welcome_ack = true;
        save_progress();
        hal_play(HAL_SOUND_TICK);
        break;
    default:
        return; /* no arc at the check button: nothing to check (free time: Biscuit's room is the Home button's) */
    }
    tick(NULL);
}

void mytoki_show_wheel(void)
{
    app.free_pet_view = false;
    app.pet_view_at = 0;
    go_page(1, false);
}

void mytoki_debug(const char *cmd)
{
    if (!strcmp(cmd, "refresh")) { request_plan(); return; }
    if (!strcmp(cmd, "sleep")) { app.sleep_test = true; return; }   /* the simulator tries the screen going off */
    /* the simulator jumped straight to a task after wake-up: the child is up (and home), so the
     * task shows at once instead of the alarm; the jump back in time doesn't start the morning over */
    if (!strcmp(cmd, "awake")) {
        app.alarm_ack = app.welcome_ack = true;
        app.imup_until = 0;
        app.snooze_until = 0;
        app.last_now_s = INT32_MIN / 2;
        /* and got up on time: the morning doesn't wait */
        int w = app.have_plan ? logic_morning_wake(app.plan, NULL) : -1;
        if (w >= 0 && app.plan->tasks[w].started_at < 0) {
            app.up_s = app.plan->tasks[w].started_at = (int32_t)app.plan->tasks[w].plan_start * 60;
            logic_morning(app.plan, app.plan->tasks[w].plan_start);
        }
        save_progress();
        return;
    }
    if (!strcmp(cmd, "crash")) system_show(SYS_SCREEN_ERROR, NULL, on_retry);
}

/* Dress-up changed what he wears: tell the server, and keep it here until the plan has it. */
static void on_outfit(void)
{
    int o[3];
    pet_get_outfit(&o[0], &o[1], &o[2]);
    char json[200];
    snprintf(json, sizeof json, "{\"type\":\"outfit\",\"child_id\":\"%s\",\"outfit\":{\"head\":\"%s\",\"face\":\"%s\",\"neck\":\"%s\"}}",
             app.plan->child.id, o[0] >= 0 ? pet_acc_names[o[0]] : "", o[1] >= 0 ? pet_acc_names[o[1]] : "",
             o[2] >= 0 ? pet_acc_names[o[2]] : "");
    hal_send(json);
    char keep[64];
    snprintf(keep, sizeof keep, "%d,%d,%d", o[0], o[1], o[2]);
    hal_store_set("outfit", keep);
}

/* My buddy: the child picked a character or colour. Tell the server, and keep it here until the
 * plan has it. */
static void on_character(void)
{
    int ch, col;
    pet_get_character(&ch, &col);
    snprintf(app.plan->child.pet, sizeof app.plan->child.pet, "%s", pet_chars[ch].name);
    char json[200];
    snprintf(json, sizeof json, "{\"type\":\"character\",\"child_id\":\"%s\",\"pet_type\":\"%s\",\"pet_color\":\"%s\"}",
             app.plan->child.id, pet_chars[ch].id, col ? pet_chars[ch].colours[col].name : "");
    hal_send(json);
    char keep[16];
    snprintf(keep, sizeof keep, "%d,%d", ch, col);
    hal_store_set("character", keep);
}

/* My pet: a long tap on the pet when nothing is on (free time, waiting, the day done, a free or
 * rest day): choose the buddy, dress it up. Not during a task, an event or school. */
void mytoki_open_pet(void)
{
    if (play_is_open() || !app.have_plan) return;
    switch (app.state) {
    case ST_FREE: case ST_FREE_DAY: case ST_WAITING: case ST_ALL_DONE: case ST_REST: case ST_WELCOME: break;
    default: return;
    }
    pet_react(home_pet(), PET_CLIP_WAVE);
    play_open_pet(app.plan->child.pet, on_outfit, on_character);
}

/* Free time with more than the five get-ready minutes left: the games. */
void mytoki_open_playtime(void)
{
    if (play_is_open()) return;
    if (app.state != ST_FREE && app.state != ST_FREE_DAY && app.state != ST_REST) return;
    int32_t left;
    const day_task_t *nx = NULL;
    char at[8] = "";
    if (app.state == ST_FREE) {
        left = app.now.free_remaining - GET_READY_S;
        if (app.now.nupcoming) {
            nx = &app.plan->tasks[app.now.upcoming[0]];
            ui_fmt_time(at, sizeof at, nx->event_start >= 0 ? nx->event_start : app.now.start[app.now.upcoming[0]]);
        }
    } else {
        /* a free or rest day: an hour at a time, and never past bedtime. Nothing is next on those
         * days (the plan's rows don't run), unless bedtime is what ends the play. */
        left = 3600;
        for (int i = 0; i < app.plan->ntasks; i++) {
            const day_task_t *t = &app.plan->tasks[i];
            int32_t until = (int32_t)t->start * 60 - app.now_s;
            if (t->system != SYS_BEDTIME || until <= 0 || until > left) continue;
            left = until;
            nx = t;
            ui_fmt_time(at, sizeof at, t->start);
        }
        app.play_until_s = app.now_s + left;
    }
    if (left <= 0) return;
    play_open(left, nx ? nx->title : "", nx ? nx->icon : "", at, app.plan->child.pet, on_outfit, on_character);
    if (app.state == ST_FREE) play_set_time_total(app.now.free_total - GET_READY_S);
}
