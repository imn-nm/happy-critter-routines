/*
 * Host tests for the day rules: device/app/day.c (the plan as it arrives) and device/app/logic.c
 * (the live rules on the device's own clock). Built natively and run by device/tests/run.py:
 *
 *     python device/tests/run.py
 *
 * The two files under test need nothing from LVGL or the HAL (only cJSON), so there are no stubs.
 * They are compiled with the undefined-behaviour checks on (an index past the end of a fixed array,
 * a number that doesn't fit, stop the test), and run.py runs every test in a process of its own, so
 * one that crashes is one failure and the rest still run.
 *
 * A test that shows a real fault in the app's code is kept and marked XFAIL with a note saying what
 * and where: it is expected to fail until the app is fixed, and the runner complains when it starts
 * passing (take the mark off then).
 */
#include "day.h"
#include "logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- the little test kit */
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("    line %d: not true: %s\n", __LINE__, #c); } } while (0)
#define EQ(a, b) do { long a_ = (long)(a), b_ = (long)(b); \
    if (a_ != b_) { fails++; printf("    line %d: %s is %ld, expected %ld (%s)\n", __LINE__, #a, a_, b_, #b); } } while (0)
#define STR(a, b) do { const char *a_ = (a), *b_ = (b); \
    if (strcmp(a_, b_)) { fails++; printf("    line %d: %s is \"%s\", expected \"%s\"\n", __LINE__, #a, a_, b_); } } while (0)

#define M(h, m) ((h) * 60 + (m))          /* minutes of the day */
#define S(h, m) (M(h, m) * 60)            /* seconds of the day */

static const char *demo_dir = "../platform/sim/web/demo";

static char *read_demo(const char *name, size_t *len)
{
    char path[600];
    snprintf(path, sizeof path, "%s/%s", demo_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("    cannot open %s\n", path); fails++; *len = 0; return calloc(1, 1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    *len = fread(b, 1, (size_t)n, f);
    b[*len] = 0;
    fclose(f);
    return b;
}

/* A plan between two fences: anything written outside the plan shows. */
typedef struct { unsigned char before[64]; day_plan_t p; unsigned char after[64]; } fenced_t;

static fenced_t *fenced_new(void)
{
    fenced_t *f = malloc(sizeof *f);
    memset(f, 0xA5, sizeof *f);
    return f;
}

static bool fence_whole(const fenced_t *f)
{
    for (size_t i = 0; i < sizeof f->before; i++) if (f->before[i] != 0xA5 || f->after[i] != 0xA5) return false;
    return true;
}

static day_plan_t *parse(const char *json)
{
    day_plan_t *p = calloc(1, sizeof *p);
    if (!day_parse(json, strlen(json), p)) { printf("    the plan did not parse\n"); fails++; }
    return p;
}

static day_plan_t *demo(const char *name)
{
    size_t n;
    char *j = read_demo(name, &n);
    day_plan_t *p = calloc(1, sizeof *p);
    if (!day_parse(j, n, p)) { printf("    %s did not parse\n", name); fails++; }
    free(j);
    return p;
}

static int ix(const day_plan_t *p, const char *id)
{
    int i = day_task_index(p, id);
    if (i < 0) { printf("    no task \"%s\" in the plan\n", id); fails++; return 0; }
    return i;
}

#define ENDS(a) (memchr((a), 0, sizeof(a)) != NULL)   /* the text has its closing zero inside its own room */

/* Everything a parsed plan must be, whatever it was parsed from. */
static void plan_sane(const day_plan_t *p)
{
    CHECK(p->ntasks <= DAY_MAX_TASKS);
    CHECK(p->nchores <= DAY_MAX_CHORES);
    CHECK(p->nrewards <= DAY_MAX_REWARDS);
    CHECK(p->nstreaks <= DAY_MAX_STREAKS);
    CHECK(p->nfree <= DAY_MAX_FREE);
    CHECK(p->nwheel >= 2 && p->nwheel <= DAY_MAX_WHEEL);
    CHECK(ENDS(p->date) && ENDS(p->child.id) && ENDS(p->child.name) && ENDS(p->child.pet) && ENDS(p->child.character));
    CHECK(ENDS(p->child.color) && ENDS(p->child.alarm_test) && ENDS(p->child.volume_set) && ENDS(p->child.star_note) && ENDS(p->child.star_note_id));
    for (int i = 0; i < 3; i++) CHECK(ENDS(p->child.outfit[i]));
    for (int i = 0; i < p->ntasks && i < DAY_MAX_TASKS; i++) {
        const day_task_t *t = &p->tasks[i];
        CHECK(ENDS(t->id) && ENDS(t->title) && ENDS(t->icon) && ENDS(t->say));
        CHECK(t->start >= 0 && t->end > t->start);
        CHECK(t->plan_start == t->start && t->plan_end == t->end);
        CHECK(t->nsteps <= DAY_MAX_STEPS);
        CHECK(t->activity >= -1 && t->activity < 18);
        CHECK(i == 0 || p->tasks[i - 1].start <= t->start);   /* sorted by start */
        for (int s = 0; s < t->nsteps && s < DAY_MAX_STEPS; s++) CHECK(ENDS(t->steps[s].id) && ENDS(t->steps[s].text));
    }
    for (int i = 0; i < p->nchores && i < DAY_MAX_CHORES; i++) CHECK(ENDS(p->chores[i].id) && ENDS(p->chores[i].title) && ENDS(p->chores[i].icon));
    for (int i = 0; i < p->nrewards && i < DAY_MAX_REWARDS; i++) {
        const day_reward_t *r = &p->rewards[i];
        CHECK(ENDS(r->id) && ENDS(r->title) && ENDS(r->icon) && ENDS(r->note) && ENDS(r->note_id));
    }
    for (int i = 0; i < p->nstreaks && i < DAY_MAX_STREAKS; i++) CHECK(ENDS(p->streaks[i].id) && ENDS(p->streaks[i].title) && ENDS(p->streaks[i].icon));
    for (int i = 0; i < p->nfree && i < DAY_MAX_FREE; i++) CHECK(ENDS(p->free[i].id) && p->free[i].start >= 0 && p->free[i].end > p->free[i].start);
    for (int i = 0; i < p->nwheel && i < DAY_MAX_WHEEL; i++) CHECK(ENDS(p->wheel[i]));
}

/* Everything "now" must be, whatever the plan and the time. */
static void now_sane(const day_plan_t *p, const logic_now_t *n)
{
    CHECK(n->current >= -1 && n->current < p->ntasks);
    CHECK(n->paused >= -1 && n->paused < p->ntasks);
    CHECK(n->nupcoming >= 0 && n->nupcoming <= 3);
    for (int k = 0; k < n->nupcoming && k < 3; k++) CHECK(n->upcoming[k] >= 0 && n->upcoming[k] < p->ntasks && n->upcoming[k] != n->current);
    CHECK(n->nstill >= 0 && n->nstill <= p->ntasks);
    for (int k = 0; k < n->nstill && k < DAY_MAX_TASKS; k++) CHECK(n->still[k] >= 0 && n->still[k] < p->ntasks);
    CHECK(n->reserve.nwin >= 0 && n->reserve.nwin <= DAY_MAX_TASKS);
    CHECK(n->reserve.reserve_task >= -1 && n->reserve.reserve_task < p->ntasks);
    CHECK(n->reserve.reserve_remaining >= 0 && n->reserve.reserve_remaining <= n->reserve.reserve_total);
    CHECK(n->free_remaining >= 0);
    CHECK(!n->free || n->current < 0);
    for (int i = 0; i < p->ntasks; i++) {
        CHECK(n->reserve.loss[i] >= 0);
        CHECK(n->start[i] >= p->tasks[i].start && n->start[i] <= n->eff_end[i]);
        CHECK(n->eff_end[i] >= p->tasks[i].end && n->eff_end[i] <= 24 * 60);
    }
}

/* The whole day, every half minute: nothing out of range at any moment. */
static void sweep(const day_plan_t *p)
{
    static logic_now_t n;
    int before = fails;
    for (int32_t s = 0; s < 24 * 3600 && fails == before; s += 30) {
        logic_now(p, s, &n);
        now_sane(p, &n);
        if (fails != before) printf("    (at %02d:%02d:%02d)\n", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    }
}

/* A string that grows, for building plans that are too big. */
typedef struct { char *s; size_t n, cap; } sb_t;
static void sb(sb_t *b, const char *fmt, ...)
{
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int need = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (b->s && (size_t)need < b->cap - b->n) { b->n += (size_t)need; return; }
        b->cap = (b->cap + (size_t)need + 1) * 2;
        b->s = realloc(b->s, b->cap);
    }
}

static const char *longtext(void)
{
    static char t[301];
    if (!t[0]) { for (int i = 0; i < 300; i++) t[i] = (char)('a' + i % 26); }
    return t;
}

/* ================================================================ day.c: times */
static void t_hhmm(void)
{
    EQ(day_parse_hhmm("07:15"), 435);
    EQ(day_parse_hhmm("00:00"), 0);
    EQ(day_parse_hhmm("23:59"), 1439);
    EQ(day_parse_hhmm("24:00"), 1440);
    EQ(day_parse_hhmm("7:5"), 425);
    EQ(day_parse_hhmm("07:15:30"), 435);   /* seconds after it are let be */
    EQ(day_parse_hhmm(NULL), -1);
    EQ(day_parse_hhmm(""), -1);
    EQ(day_parse_hhmm("soon"), -1);
    EQ(day_parse_hhmm("12"), -1);
    EQ(day_parse_hhmm("12:"), -1);
    EQ(day_parse_hhmm(":30"), -1);
    EQ(day_parse_hhmm("12:60"), -1);
    EQ(day_parse_hhmm("25:00"), -1);
    EQ(day_parse_hhmm("-1:00"), -1);
    EQ(day_parse_hhmm(" 07:15"), -1);
}

static void t_hhmm_past_midnight(void)
{
    /* the day has 24 hours: 24:00 is its end, 24:30 is not a time of this day */
    EQ(day_parse_hhmm("24:01"), -1);
    EQ(day_parse_hhmm("24:30"), -1);
    EQ(day_parse_hhmm("24:59"), -1);
}

static void t_hhmm_too_many_digits(void)
{
    EQ(day_parse_hhmm("99999999999999999999:00"), -1);
    EQ(day_parse_hhmm("07:99999999999999999999"), -1);
    EQ(day_parse_hhmm("4294967303:15"), -1);   /* 2^32 + 7: must not read as 07:15 */
}

/* ================================================================ day.c: the demo days */
static void t_parse_school_day(void)
{
    day_plan_t *p = demo("school-day.json");
    plan_sane(p);
    EQ(p->ntasks, 12);
    STR(p->child.name, "Amira");
    STR(p->child.pet, "Biscuit");
    STR(p->child.id, "demo-amira");
    EQ(p->child.stars, 41);
    EQ(p->child.wake, M(7, 0));
    EQ(p->child.picture, false);
    /* what an older plan doesn't say */
    EQ(p->child.alarm, true);
    EQ(p->child.next_alarm, true);
    EQ(p->child.worm, true);
    EQ(p->child.next_wake, -1);
    EQ(p->child.volume, -1);
    EQ(p->child.star_note_stars, 1);
    STR(p->child.outfit[0], "");
    EQ(p->rest_day, false);

    static const char *ORDER[] = { "wake", "dress", "breakfast", "teeth-am", "school", "snack", "homework", "soccer", "dinner", "piano", "routine", "bedtime" };
    for (int i = 0; i < 12 && i < p->ntasks; i++) STR(p->tasks[i].id, ORDER[i]);

    const day_task_t *t = &p->tasks[ix(p, "wake")];
    EQ(t->system, SYS_WAKE); EQ(t->start, M(7, 0)); EQ(t->end, M(7, 15)); EQ(t->done_at, -1); EQ(t->started_at, -1); EQ(t->event_start, -1);
    t = &p->tasks[ix(p, "dress")];
    STR(t->title, "Get Dressed"); STR(t->icon, "shirt"); EQ(t->nsteps, 4); STR(t->steps[3].id, "d4"); STR(t->steps[1].text, "Put on your pants");
    EQ(t->system, SYS_NONE); EQ(t->late, LATE_KEEP); EQ(t->important, false); EQ(t->activity, -1);
    EQ(p->tasks[ix(p, "breakfast")].system, SYS_BREAKFAST);
    EQ(p->tasks[ix(p, "school")].system, SYS_SCHOOL);
    EQ(p->tasks[ix(p, "school")].end, M(15, 0));
    t = &p->tasks[ix(p, "soccer")];
    EQ(t->event, true); EQ(t->start, M(16, 0)); EQ(t->event_start, M(16, 15)); EQ(t->nsteps, 3);
    EQ(p->tasks[ix(p, "dinner")].system, SYS_DINNER);
    EQ(p->tasks[ix(p, "piano")].important, true);
    EQ(p->tasks[ix(p, "routine")].bedtime_routine, true);
    EQ(p->tasks[ix(p, "routine")].nsteps, 5);
    EQ(p->tasks[ix(p, "bedtime")].system, SYS_BEDTIME);

    EQ(p->nchores, 3);
    STR(p->chores[0].id, "dishwasher"); EQ(p->chores[0].from, M(15, 0)); EQ(p->chores[0].to, M(19, 0)); EQ(p->chores[0].done, false);
    STR(p->chores[2].id, "fish"); EQ(p->chores[2].from, -1); EQ(p->chores[2].to, -1);
    EQ(p->nrewards, 3);
    STR(p->rewards[0].title, "Ice Cream Trip"); EQ(p->rewards[0].cost, 20); EQ(p->rewards[0].color, 0xF59A76); EQ(p->rewards[0].state, REWARD_NONE);
    EQ(p->rewards[2].state, REWARD_WAITING);
    EQ(p->nstreaks, 0);
    EQ(p->nwheel, 6);
    STR(p->wheel[0], "Draw"); STR(p->wheel[5], "Dance");
    EQ(day_task_index(p, "nothing"), -1);
    free(p);
}

static void t_parse_running_late(void)
{
    day_plan_t *p = demo("running-late.json");
    plan_sane(p);
    EQ(p->ntasks, 9);
    STR(p->child.outfit[0], "wizard"); STR(p->child.outfit[1], ""); STR(p->child.outfit[2], "");
    EQ(p->tasks[ix(p, "piano")].important, true);
    EQ(p->tasks[ix(p, "desk")].important, true);
    EQ(p->tasks[ix(p, "snack")].important, false);
    EQ(p->tasks[ix(p, "soccer")].event_start, M(16, 30));
    EQ(p->nstreaks, 1);
    STR(p->streaks[0].title, "Bedtime"); EQ(p->streaks[0].goal, 5); EQ(p->streaks[0].count, 4); EQ(p->streaks[0].prize, 5); EQ(p->streaks[0].night, true);
    free(p);
}

static void t_parse_all_demo_days(void)
{
    static const char *DAYS[] = { "school-day.json", "running-late.json", "free-day.json", "rest-day.json", "weekend.json" };
    for (int d = 0; d < 5; d++) {
        day_plan_t *p = demo(DAYS[d]);
        plan_sane(p);
        sweep(p);
        free(p);
    }
}

static void t_parse_fields(void)
{
    day_plan_t *p = parse(
        "{\"date\":\"2026-12-18\",\"rest_day\":true,"
        "\"child\":{\"id\":\"c1\",\"name\":\"Noora\",\"pet\":\"\",\"character\":\"fox\",\"color\":\"plum\",\"picture\":true,\"worm\":false,"
        "\"stars\":7,\"wake\":\"06:45\",\"alarm\":false,\"next_wake\":\"08:00\",\"next_alarm\":false,\"alarm_test\":\"2026-12-18 07:00:00\","
        "\"volume\":60,\"volume_set\":\"2026-12-18 06:00:00\",\"star_note\":\"For tidying up\",\"star_note_id\":\"n1\",\"star_note_stars\":3,"
        "\"outfit\":{\"head\":\"crown\",\"face\":\"glasses\",\"neck\":\"scarf\"}},"
        "\"tasks\":["
        "{\"id\":\"b\",\"title\":\"Later\",\"start\":\"16:00\",\"end\":\"16:30\",\"late\":\"shorten\",\"min\":10,\"activity\":\"reading\",\"say\":\"Book time!\"},"
        "{\"id\":\"a\",\"title\":\"Sooner\",\"start\":\"09:00\",\"end\":\"09:30\",\"fun\":true,\"needs_start\":true,\"started_at\":\"09:05\",\"done_at\":\"09:20\"},"
        "{\"id\":\"c\",\"title\":\"Set time\",\"start\":\"12:00\",\"end\":\"12:30\",\"fixed\":true,\"late\":\"skip\",\"system\":\"lunch\"},"
        "{\"id\":\"d\",\"title\":\"Fun kept\",\"start\":\"13:00\",\"end\":\"13:30\",\"fun\":true,\"late\":\"keep\"},"
        "{\"id\":\"e\",\"title\":\"Party\",\"start\":\"14:00\",\"end\":\"15:00\",\"event\":true}],"
        "\"free_time\":[{\"id\":\"f1\",\"start\":\"10:00\",\"end\":\"10:30\"}],"
        "\"rewards\":[{\"id\":\"r1\",\"title\":\"A\",\"state\":\"approved\",\"color\":\"#0000ff\"},{\"id\":\"r2\",\"title\":\"B\",\"state\":\"denied\",\"note\":\"Maybe at the weekend!\",\"note_id\":\"x9\"},"
        "{\"id\":\"r3\",\"title\":\"C\",\"state\":\"pending\"},{\"id\":\"r4\",\"title\":\"D\",\"color\":\"blue\"}],"
        "\"wheel\":[\"One\",\"Two\",\"Three\"]}");
    plan_sane(p);
    STR(p->date, "2026-12-18");
    EQ(p->rest_day, true);
    STR(p->child.pet, "Biscuit");   /* no name for the pet: Biscuit */
    STR(p->child.character, "fox"); STR(p->child.color, "plum");
    EQ(p->child.picture, true); EQ(p->child.worm, false); EQ(p->child.alarm, false); EQ(p->child.next_alarm, false);
    EQ(p->child.wake, M(6, 45)); EQ(p->child.next_wake, M(8, 0)); EQ(p->child.volume, 60); EQ(p->child.star_note_stars, 3);
    STR(p->child.alarm_test, "2026-12-18 07:00:00"); STR(p->child.star_note, "For tidying up"); STR(p->child.star_note_id, "n1");
    STR(p->child.outfit[0], "crown"); STR(p->child.outfit[1], "glasses"); STR(p->child.outfit[2], "scarf");
    EQ(p->ntasks, 5);
    STR(p->tasks[0].id, "a");   /* sorted by start, whatever order they came in */
    EQ(p->tasks[0].fun, true); EQ(p->tasks[0].late, LATE_SKIP);   /* fun time gives way unless told otherwise */
    EQ(p->tasks[0].needs_start, true); EQ(p->tasks[0].started_at, S(9, 5)); EQ(p->tasks[0].done_at, S(9, 20));
    const day_task_t *c = &p->tasks[ix(p, "c")];
    EQ(c->fixed, true); EQ(c->late, LATE_SKIP); EQ(c->system, SYS_LUNCH);
    EQ(p->tasks[ix(p, "d")].late, LATE_KEEP);
    const day_task_t *b = &p->tasks[ix(p, "b")];
    EQ(b->late, LATE_SHORTEN); EQ(b->min_minutes, 10); EQ(b->activity, 3); STR(b->say, "Book time!");
    const day_task_t *e = &p->tasks[ix(p, "e")];
    EQ(e->event, true); EQ(e->event_start, M(14, 0));   /* an event with no get-ready time starts when its block does */
    EQ(p->nfree, 1); STR(p->free[0].id, "f1"); EQ(p->free[0].start, M(10, 0)); EQ(p->free[0].end, M(10, 30));
    EQ(p->nrewards, 4);
    EQ(p->rewards[0].state, REWARD_APPROVED); EQ(p->rewards[0].color, 0x0000ff);
    EQ(p->rewards[1].state, REWARD_DENIED); STR(p->rewards[1].note, "Maybe at the weekend!"); STR(p->rewards[1].note_id, "x9");
    EQ(p->rewards[2].state, REWARD_WAITING);
    EQ(p->rewards[3].color, 0xEEE9DA);   /* not a "#rrggbb": the plain colour */
    EQ(p->nwheel, 3); STR(p->wheel[2], "Three");
    free(p);
}

/* ================================================================ day.c: too much of everything */
static char *oversized(bool long_text)
{
    const char *x = long_text ? longtext() : "x";
    sb_t b = { 0 };
    sb(&b, "{\"date\":\"%s\",\"rest_day\":false,\"child\":{\"id\":\"%s\",\"name\":\"%s\",\"pet\":\"%s\",\"character\":\"%s\",\"color\":\"%s\","
           "\"alarm_test\":\"%s\",\"volume_set\":\"%s\",\"star_note\":\"%s\",\"star_note_id\":\"%s\",\"wake\":\"07:00\","
           "\"outfit\":{\"head\":\"%s\",\"face\":\"%s\",\"neck\":\"%s\"}},\"tasks\":[", x, x, x, x, x, x, x, x, x, x, x, x, x);
    for (int i = 0; i < DAY_MAX_TASKS + 25; i++) {
        int start = 6 * 60 + i * 12;   /* 06:00, 06:12 ... 18:48 */
        sb(&b, "%s{\"id\":\"t%d-%s\",\"title\":\"%s\",\"icon\":\"%s\",\"say\":\"%s\",\"start\":\"%02d:%02d\",\"end\":\"%02d:%02d\","
               "\"system\":\"%s\",\"late\":\"%s\",\"activity\":\"%s\",\"important\":%s,\"steps\":[",
           i ? "," : "", i, x, x, x, x, start / 60, start % 60, (start + 10) / 60, (start + 10) % 60, x, x, x, i % 3 ? "false" : "true");
        for (int s = 0; s < DAY_MAX_STEPS + 15; s++) sb(&b, "%s{\"id\":\"s%d-%s\",\"text\":\"%s\"}", s ? "," : "", s, x, x);
        sb(&b, "]}");
    }
    sb(&b, "],\"chores\":[");
    for (int i = 0; i < DAY_MAX_CHORES + 24; i++) sb(&b, "%s{\"id\":\"c%d-%s\",\"title\":\"%s\",\"icon\":\"%s\",\"from\":\"15:00\",\"to\":\"19:00\"}", i ? "," : "", i, x, x, x);
    sb(&b, "],\"free_time\":[");
    for (int i = 0; i < DAY_MAX_FREE + 6; i++) sb(&b, "%s{\"id\":\"f%d-%s\",\"start\":\"%02d:00\",\"end\":\"%02d:30\"}", i ? "," : "", i, x, 10 + i, 10 + i);
    sb(&b, "],\"rewards\":[");
    for (int i = 0; i < DAY_MAX_REWARDS + 18; i++)
        sb(&b, "%s{\"id\":\"r%d-%s\",\"title\":\"%s\",\"icon\":\"%s\",\"color\":\"#%s\",\"state\":\"%s\",\"note\":\"%s\",\"note_id\":\"%s\",\"cost\":5}", i ? "," : "", i, x, x, x, x, x, x, x);
    sb(&b, "],\"streaks\":[");
    for (int i = 0; i < DAY_MAX_STREAKS + 6; i++) sb(&b, "%s{\"id\":\"k%d-%s\",\"title\":\"%s\",\"icon\":\"%s\",\"goal\":5,\"count\":2,\"prize\":3}", i ? "," : "", i, x, x, x);
    sb(&b, "],\"wheel\":[");
    for (int i = 0; i < DAY_MAX_WHEEL + 12; i++) sb(&b, "%s\"w%d-%s\"", i ? "," : "", i, x);
    sb(&b, "]}");
    return b.s;
}

static void too_much(bool long_text)
{
    char *j = oversized(long_text);
    fenced_t *f = fenced_new();
    CHECK(day_parse(j, strlen(j), &f->p));
    CHECK(fence_whole(f));
    const day_plan_t *p = &f->p;
    plan_sane(p);
    /* the first ones are kept, the rest left out */
    EQ(p->ntasks, DAY_MAX_TASKS);
    EQ(p->nchores, DAY_MAX_CHORES);
    EQ(p->nrewards, DAY_MAX_REWARDS);
    EQ(p->nstreaks, DAY_MAX_STREAKS);
    EQ(p->nfree, DAY_MAX_FREE);
    EQ(p->nwheel, DAY_MAX_WHEEL);
    for (int i = 0; i < p->ntasks; i++) EQ(p->tasks[i].nsteps, DAY_MAX_STEPS);
    EQ(p->tasks[0].start, M(6, 0));
    EQ(p->tasks[DAY_MAX_TASKS - 1].start, M(6, 0) + (DAY_MAX_TASKS - 1) * 12);
    if (long_text) {
        /* cut to what fits, never past it */
        EQ(strlen(p->date), sizeof p->date - 1);
        EQ(strlen(p->child.name), sizeof p->child.name - 1);
        EQ(strlen(p->child.outfit[2]), sizeof p->child.outfit[2] - 1);
        EQ(strlen(p->tasks[3].title), sizeof p->tasks[3].title - 1);
        EQ(strlen(p->tasks[3].steps[9].text), sizeof p->tasks[3].steps[9].text - 1);
        EQ(strlen(p->rewards[11].note), sizeof p->rewards[11].note - 1);
        EQ(strlen(p->wheel[7]), sizeof p->wheel[7] - 1);
        EQ(p->tasks[0].system, SYS_NONE);
        EQ(p->tasks[0].late, LATE_KEEP);
        EQ(p->tasks[0].activity, -1);
    }
    /* and the live rules on a day that full */
    sweep(p);
    static day_plan_t q;
    q = *p;
    logic_morning(&q, M(6, 30));
    logic_pull_forward(&q, 5, S(6, 1));
    CHECK(q.ntasks == DAY_MAX_TASKS);
    sweep(&q);
    free(f);
    free(j);
}

static void t_too_many(void) { too_much(false); }
static void t_too_long(void) { too_much(true); }

static void t_huge_numbers(void)
{
    /* numbers no plan should hold: they must come out as something, not stop the device */
    fenced_t *f = fenced_new();
    const char *j =
        "{\"child\":{\"name\":\"A\",\"stars\":1e30,\"volume\":-1e30,\"star_note_stars\":99999999999},"
        "\"tasks\":[{\"id\":\"a\",\"start\":\"09:00\",\"end\":\"09:30\",\"min\":1e300,\"late\":\"shorten\"}],"
        "\"rewards\":[{\"id\":\"r\",\"cost\":-1e30}],"
        "\"streaks\":[{\"id\":\"s\",\"goal\":1e30,\"count\":-5,\"prize\":1e30}]}";
    CHECK(day_parse(j, strlen(j), &f->p));
    CHECK(fence_whole(f));
    plan_sane(&f->p);
    sweep(&f->p);
    free(f);
}

/* ================================================================ day.c: missing and broken */
static void refused(const char *json, size_t len)
{
    fenced_t *f = fenced_new();
    bool ok = day_parse(json, len, &f->p);
    if (ok) { fails++; printf("    taken as a plan: %.60s\n", json); }
    /* refused: what was there before is untouched */
    const unsigned char *b = (const unsigned char *)&f->p;
    bool untouched = true;
    for (size_t i = 0; i < sizeof f->p && untouched; i++) untouched = b[i] == 0xA5;
    CHECK(untouched);
    CHECK(fence_whole(f));
    free(f);
}

static void t_not_a_plan(void)
{
    static const char *BAD[] = {
        "", " ", "null", "true", "42", "\"a plan\"", "[]", "{}", "{", "{\"child\":", "not json at all",
        "{\"child\":null}", "{\"child\":[]}", "{\"child\":\"Amira\"}", "{\"child\":7,\"tasks\":[]}",
        "{\"child\":{},\"tasks\":5}", "{\"child\":{},\"tasks\":{}}", "{\"child\":{},\"tasks\":\"none\"}", "{\"child\":{},\"tasks\":null}",
        "{\"tasks\":[]}",
        "<html><body>502 Bad Gateway</body></html>",
    };
    for (unsigned i = 0; i < sizeof BAD / sizeof BAD[0]; i++) refused(BAD[i], strlen(BAD[i]));
    refused("{\"child\":{},\"tasks\":[]}", 0);    /* nothing arrived */
    refused("{\"child\":{},\"tasks\":[]}", 10);   /* cut short */
}

static void t_missing_fields(void)
{
    day_plan_t *p = parse("{\"child\":{}}");
    plan_sane(p);
    EQ(p->ntasks, 0); EQ(p->nchores, 0); EQ(p->nrewards, 0); EQ(p->nstreaks, 0); EQ(p->nfree, 0);
    STR(p->date, ""); STR(p->child.name, ""); STR(p->child.pet, "Biscuit");
    EQ(p->child.wake, -1); EQ(p->child.next_wake, -1); EQ(p->child.stars, 0); EQ(p->child.volume, -1);
    EQ(p->child.alarm, true); EQ(p->child.worm, true);
    EQ(p->nwheel, 6);   /* fewer than two of their own: the starter wheel */
    STR(p->wheel[0], "Draw");
    static logic_now_t n;
    logic_now(p, S(12, 0), &n);
    now_sane(p, &n);
    EQ(n.current, -1); EQ(n.has_timed, false); EQ(n.day_over, false); EQ(n.free, false);
    EQ(n.wake, M(7, 0));   /* no wake-up time: 7:00 */
    EQ(logic_morning_wake(p, NULL), -1);
    logic_morning(p, M(8, 0));
    logic_pull_forward(p, 0, S(8, 0));
    logic_pull_forward(p, -1, S(8, 0));
    EQ(logic_can_pull(p, -1, S(8, 0)), false);
    free(p);
}

static void t_broken_fields(void)
{
    day_plan_t *p = parse(
        "{\"date\":20261218,\"rest_day\":\"yes\","
        "\"child\":{\"id\":5,\"name\":null,\"pet\":[],\"stars\":\"many\",\"wake\":700,\"alarm\":\"off\",\"worm\":0,\"outfit\":\"hat\",\"picture\":1,\"volume\":\"loud\"},"
        "\"tasks\":[5,null,\"task\",[],{},true,"
        "{\"id\":\"no-times\"},"
        "{\"id\":\"no-end\",\"start\":\"09:00\"},"
        "{\"id\":\"no-start\",\"end\":\"09:00\"},"
        "{\"id\":\"backwards\",\"start\":\"10:00\",\"end\":\"09:00\"},"
        "{\"id\":\"empty\",\"start\":\"10:00\",\"end\":\"10:00\"},"
        "{\"id\":\"number-times\",\"start\":900,\"end\":930},"
        "{\"id\":\"bad-times\",\"start\":\"nine\",\"end\":\"ten\"},"
        "{\"id\":\"late-hour\",\"start\":\"25:00\",\"end\":\"26:00\"},"
        "{\"id\":7,\"title\":{},\"icon\":[],\"say\":null,\"start\":\"11:00\",\"end\":\"11:30\",\"important\":\"true\",\"fun\":1,\"event\":\"yes\","
        "\"system\":\"brunch\",\"late\":\"never\",\"activity\":\"flying\",\"min\":\"5\",\"started_at\":\"then\",\"done_at\":1100,"
        "\"steps\":[1,null,\"step\",{\"id\":8,\"text\":[]},{\"id\":\"ok\",\"text\":\"Real step\"}]},"
        "{\"id\":\"steps-not-a-list\",\"start\":\"12:00\",\"end\":\"12:30\",\"steps\":\"brush\"},"
        "{\"id\":\"steps-a-number\",\"start\":\"13:00\",\"end\":\"13:30\",\"steps\":3}],"
        "\"chores\":\"none\",\"rewards\":7,\"streaks\":null,\"free_time\":[{\"id\":\"f\"},{\"id\":\"g\",\"start\":\"12:00\",\"end\":\"11:00\"},5],"
        "\"wheel\":[1,null,\"Solo\",{}]}");
    plan_sane(p);
    STR(p->date, ""); STR(p->child.id, ""); STR(p->child.name, ""); STR(p->child.pet, "Biscuit");
    EQ(p->rest_day, false); EQ(p->child.stars, 0); EQ(p->child.wake, -1); EQ(p->child.volume, -1); EQ(p->child.picture, false);
    EQ(p->child.alarm, true); EQ(p->child.worm, true);   /* only a real "false" turns them off */
    /* only the rows with a real start and a later end are tasks */
    EQ(p->ntasks, 3);
    const day_task_t *t = &p->tasks[0];
    STR(t->id, ""); STR(t->title, ""); STR(t->icon, ""); STR(t->say, "");
    EQ(t->start, M(11, 0)); EQ(t->important, false); EQ(t->fun, false); EQ(t->event, false); EQ(t->event_start, -1);
    EQ(t->system, SYS_NONE); EQ(t->late, LATE_KEEP); EQ(t->activity, -1); EQ(t->min_minutes, 0); EQ(t->started_at, -1); EQ(t->done_at, -1);
    STR(t->steps[t->nsteps ? t->nsteps - 1 : 0].text, "Real step");
    STR(p->tasks[1].id, "steps-not-a-list"); EQ(p->tasks[1].nsteps, 0);
    STR(p->tasks[2].id, "steps-a-number"); EQ(p->tasks[2].nsteps, 0);
    EQ(p->nchores, 0); EQ(p->nrewards, 0); EQ(p->nstreaks, 0); EQ(p->nfree, 0);
    EQ(p->nwheel, 6);   /* one word of their own is not a wheel */
    sweep(p);
    free(p);
}

static void t_steps_that_are_not_steps(void)
{
    /* a step is {id, text}: a number, a word or a step with no words is not one */
    day_plan_t *p = parse("{\"child\":{},\"tasks\":[{\"id\":\"a\",\"start\":\"11:00\",\"end\":\"11:30\","
                          "\"steps\":[1,null,\"step\",{\"id\":8,\"text\":[]},{\"id\":\"ok\",\"text\":\"Real step\"}]}]}");
    EQ(p->tasks[0].nsteps, 1);
    STR(p->tasks[0].steps[0].text, "Real step");
    free(p);
}

static void t_same_id_twice(void)
{
    /* two rows with one id (or none): the first is the one found, nothing else goes wrong */
    day_plan_t *p = parse("{\"child\":{},\"tasks\":[{\"id\":\"a\",\"start\":\"09:00\",\"end\":\"09:30\"},{\"id\":\"a\",\"start\":\"10:00\",\"end\":\"10:30\"},"
                          "{\"start\":\"11:00\",\"end\":\"11:30\"},{\"start\":\"11:00\",\"end\":\"11:30\"}]}");
    plan_sane(p);
    EQ(p->ntasks, 4);
    EQ(day_task_index(p, "a"), 0);
    EQ(day_task_index(p, ""), 2);
    sweep(p);
    free(p);
}

/* Cut short at every length, and with bytes changed: never a crash, never a plan that is out of
 * range, and the live rules run on whatever is taken. */
static void t_cut_short_anywhere(void)
{
    size_t n;
    char *j = read_demo("school-day.json", &n);
    static day_plan_t p;
    static logic_now_t now;
    int taken = 0;
    while (n && j[n - 1] != '}') n--;   /* (what follows the last brace is only an empty line) */
    CHECK(n > 100);
    for (size_t k = 0; k + 1 <= n - 1; k++) {
        if (!day_parse(j, k, &p)) continue;
        taken++;
        plan_sane(&p);
        logic_now(&p, S(15, 5), &now);
        now_sane(&p, &now);
    }
    EQ(taken, 0);   /* a day cut short is not a day */
    free(j);
}

static void t_bytes_changed(void)
{
    static const char *DAYS[] = { "school-day.json", "running-late.json" };
    static const char SWAP[] = "\"{}[]:,0123456789-.eE tfn\\\0x";
    static day_plan_t p;
    static logic_now_t now;
    uint32_t r = 12345;
    int taken = 0;
    for (int d = 0; d < 2; d++) {
        size_t n;
        char *j = read_demo(DAYS[d], &n);
        char *m = malloc(n + 1);
        for (int round = 0; round < 6000 && n; round++) {
            memcpy(m, j, n + 1);
            int changes = 1 + round % 3;
            for (int c = 0; c < changes; c++) {
                r = r * 1664525u + 1013904223u;
                size_t at = (r >> 8) % n;
                r = r * 1664525u + 1013904223u;
                m[at] = SWAP[(r >> 8) % (sizeof SWAP - 1)];
            }
            if (!day_parse(m, n, &p)) continue;
            taken++;
            int before = fails;
            plan_sane(&p);
            for (int h = 6; h < 24 && fails == before; h += 1) {
                logic_now(&p, S(h, 20), &now);
                now_sane(&p, &now);
            }
            logic_morning(&p, M(7, 40));
            if (p.ntasks > 1) logic_pull_forward(&p, 1 + round % (p.ntasks - 1), S(7, 2));
            logic_now(&p, S(7, 45), &now);
            now_sane(&p, &now);
            if (fails != before) { printf("    (round %d of %s)\n", round, DAYS[d]); break; }
        }
        free(m);
        free(j);
    }
    CHECK(taken > 1000);   /* most single changes still leave a plan: the test did test something */
}

static void t_sort_and_find(void)
{
    day_plan_t *p = demo("school-day.json");
    int snack = ix(p, "snack");
    p->tasks[snack].start = M(6, 0);
    p->tasks[snack].end = M(6, 25);
    day_sort(p);
    STR(p->tasks[0].id, "snack");
    STR(p->tasks[1].id, "wake");
    for (int i = 1; i < p->ntasks; i++) CHECK(p->tasks[i - 1].start <= p->tasks[i].start);
    EQ(day_task_index(p, "snack"), 0);
    EQ(day_task_index(p, "bedtime"), 11);
    EQ(day_task_index(p, ""), -1);
    free(p);
}

/* ================================================================ logic.c: a school day, hour by hour */
static logic_now_t N;
static const logic_now_t *at(const day_plan_t *p, int32_t s)
{
    logic_now(p, s, &N);
    now_sane(p, &N);
    return &N;
}

static void t_school_day_through_the_day(void)
{
    day_plan_t *p = demo("school-day.json");
    const logic_now_t *n;

    n = at(p, S(6, 30));   /* before wake-up */
    EQ(n->before_wake, true); EQ(n->current, -1); EQ(n->day_over, false); EQ(n->has_timed, true); EQ(n->wake, M(7, 0));
    EQ(n->upcoming[0], ix(p, "wake")); EQ(n->drowsy, false);

    n = at(p, S(7, 5));    /* Wake Up is on */
    EQ(n->before_wake, false); EQ(n->current, ix(p, "wake")); EQ(n->overdue, false); EQ(n->free, false);
    EQ(n->nupcoming, 3); EQ(n->upcoming[0], ix(p, "dress")); EQ(n->upcoming[1], ix(p, "breakfast")); EQ(n->upcoming[2], ix(p, "teeth-am"));
    EQ(logic_minutes_left(n, p, n->current, S(7, 5)), 10);
    EQ(logic_start(n, p, ix(p, "dress")), M(7, 15));

    n = at(p, S(7, 20));   /* not ticked, not must-finish: the day moves on */
    EQ(n->current, ix(p, "dress")); EQ(n->nstill, 0); EQ(n->overdue, false);

    n = at(p, S(7, 29) + 59);   /* the last second of a row is still that row */
    EQ(n->current, ix(p, "dress")); EQ(logic_minutes_left(n, p, n->current, S(7, 29) + 59), 1);
    n = at(p, S(7, 30));
    EQ(n->current, ix(p, "breakfast"));

    n = at(p, S(8, 15));   /* between Brush Teeth and School: free time */
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_total, 20 * 60); EQ(n->free_remaining, 15 * 60);
    EQ(n->upcoming[0], ix(p, "school"));

    n = at(p, S(10, 0));
    EQ(n->current, ix(p, "school")); EQ(n->free, false); EQ(n->upcoming[0], ix(p, "snack"));
    EQ(logic_minutes_left(n, p, n->current, S(10, 0)), 300);

    n = at(p, S(15, 5));   /* home from school, snack at 15:15 */
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_total, 15 * 60); EQ(n->free_remaining, 10 * 60);

    n = at(p, S(16, 30));  /* the event, get-ready time and all */
    EQ(n->current, ix(p, "soccer")); EQ(n->upcoming[0], ix(p, "dinner"));

    n = at(p, S(17, 45));
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_remaining, 15 * 60);

    n = at(p, S(18, 50));  /* a must-finish task in its own time: not late */
    EQ(n->current, ix(p, "piano")); EQ(n->overdue, false); EQ(n->drowsy, false);

    n = at(p, S(21, 0));   /* the last row is over */
    EQ(n->day_over, true);
    n = at(p, S(23, 59) + 59);
    EQ(n->day_over, true);

    sweep(p);
    free(p);
}

static void t_done_early_frees_the_rest(void)
{
    day_plan_t *p = demo("school-day.json");
    p->tasks[ix(p, "wake")].done_at = S(7, 5);
    const logic_now_t *n = at(p, S(7, 6));
    /* done at 7:05: the ten minutes to Get Dressed are free time */
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_total, 10 * 60); EQ(n->free_remaining, 9 * 60); EQ(n->upcoming[0], ix(p, "dress"));
    n = at(p, S(7, 15));
    EQ(n->current, ix(p, "dress"));
    /* everything ticked: nothing is on, nothing waits */
    for (int i = 0; i < p->ntasks; i++) p->tasks[i].done_at = p->tasks[i].start * 60 + 60;
    n = at(p, S(12, 0));
    EQ(n->current, -1); EQ(n->nupcoming, 0); EQ(n->nstill, 0); EQ(n->free, false); EQ(n->day_over, false);
    free(p);
}

static void t_drowsy_before_bed(void)
{
    day_plan_t *p = demo("school-day.json");
    EQ(at(p, S(19, 19))->drowsy, false);
    EQ(at(p, S(19, 20))->drowsy, true);    /* 40 minutes to bedtime */
    EQ(at(p, S(19, 59))->drowsy, true);
    EQ(at(p, S(20, 0))->drowsy, false);    /* bedtime itself */
    free(p);
}

static void t_straight_to_bed(void)
{
    day_plan_t *p = demo("school-day.json");
    p->tasks[ix(p, "piano")].done_at = S(19, 10);
    p->tasks[ix(p, "routine")].done_at = S(19, 50);
    const logic_now_t *n = at(p, S(19, 52));
    /* the bedtime routine is done and bed is next: no free time in between */
    EQ(n->current, ix(p, "bedtime")); EQ(n->free, false);
    free(p);
}

/* ================================================================ logic.c: a task ending at 24:00 */
static void t_ends_at_midnight(void)
{
    day_plan_t *p = parse("{\"child\":{\"wake\":\"07:00\"},\"tasks\":["
                          "{\"id\":\"wake\",\"start\":\"07:00\",\"end\":\"07:15\",\"system\":\"wake\"},"
                          "{\"id\":\"movie\",\"title\":\"Movie night\",\"start\":\"22:00\",\"end\":\"24:00\"}]}");
    plan_sane(p);
    EQ(p->tasks[1].end, 24 * 60);
    const logic_now_t *n = at(p, S(23, 59) + 59);   /* the last second of the day */
    EQ(n->day_over, false); EQ(n->current, 1); EQ(n->eff_end[1], 24 * 60);
    EQ(logic_minutes_left(n, p, 1, S(23, 59) + 59), 1);
    EQ(logic_minutes_left(n, p, 1, S(22, 0)), 120);
    sweep(p);
    free(p);

    /* bedtime until midnight, and a started task that would run past it */
    p = parse("{\"child\":{},\"tasks\":["
              "{\"id\":\"tv\",\"start\":\"19:30\",\"end\":\"20:00\",\"needs_start\":true,\"started_at\":\"19:45\"},"
              "{\"id\":\"bedtime\",\"start\":\"20:00\",\"end\":\"24:00\",\"system\":\"bedtime\"}]}");
    n = at(p, S(19, 50));
    EQ(n->current, 0); EQ(n->eff_end[0], M(20, 0));   /* nothing past bedtime */
    n = at(p, S(23, 30));
    EQ(n->current, 1); EQ(n->day_over, false);
    sweep(p);
    free(p);

    /* no bedtime at all: a started task stops at the end of the day */
    p = parse("{\"child\":{},\"tasks\":[{\"id\":\"late\",\"start\":\"23:30\",\"end\":\"24:00\",\"needs_start\":true,\"started_at\":\"23:45\"}]}");
    n = at(p, S(23, 50));
    EQ(n->current, 0); EQ(n->eff_end[0], 24 * 60); EQ(n->run_start[0], M(23, 45));
    sweep(p);
    free(p);
}

/* ================================================================ logic.c: running late */
static void t_must_finish_runs_late(void)
{
    day_plan_t *p = demo("school-day.json");
    int piano = ix(p, "piano"), routine = ix(p, "routine"), bedtime = ix(p, "bedtime");
    const logic_now_t *n;

    n = at(p, S(19, 20));   /* five minutes over, in what was free time */
    EQ(n->current, piano); EQ(n->overdue, true); EQ(n->nstill, 0); EQ(n->free, false);
    EQ(n->upcoming[0], routine);
    /* the free time before the bedtime routine pays: 25 minutes of it, 5 gone */
    EQ(n->reserve.free_reserve, true); EQ(n->reserve.reserve_task, -1);
    EQ(n->reserve.reserve_total, 25 * 60); EQ(n->reserve.reserve_remaining, 20 * 60);
    const free_window_t *w = &n->reserve.win[n->reserve.nwin - 1];
    EQ(w->original_start, S(19, 15)); EQ(w->start, S(19, 20)); EQ(w->end, S(19, 40));
    /* nothing else moved */
    for (int i = 0; i < p->ntasks; i++) { EQ(n->reserve.loss[i], 0); EQ(n->start[i], p->tasks[i].start); }

    n = at(p, S(19, 45));   /* still at it when the bedtime routine should be on: piano stays in front */
    EQ(n->current, piano); EQ(n->overdue, true); EQ(n->upcoming[0], routine); EQ(n->drowsy, true);
    EQ(n->reserve.free_reserve, false);
    /* the routine and bedtime are not "skip if needed": they keep their time */
    EQ(n->reserve.loss[routine], 0); EQ(n->reserve.loss[bedtime], 0); EQ(n->start[bedtime], M(20, 0));

    n = at(p, S(20, 5));    /* bedtime wins: piano waits in "other things to finish" */
    EQ(n->current, bedtime); EQ(n->overdue, false); EQ(n->nstill, 1); EQ(n->still[0], piano);

    /* done ten minutes late: the day carries on, the ten minutes stay gone */
    p->tasks[piano].done_at = S(19, 25);
    n = at(p, S(19, 30));
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_total, 15 * 60); EQ(n->free_remaining, 10 * 60); EQ(n->nstill, 0);
    free(p);
}

static void t_running_late_day(void)
{
    day_plan_t *p = demo("running-late.json");
    int piano = ix(p, "piano"), desk = ix(p, "desk"), snack = ix(p, "snack");
    const logic_now_t *n;
    enum { AFTER_SNACK = 3 };   /* the day's free times: 7:15, 8:00, 14:30, then 15:50 to 16:15 after Snack */

    n = at(p, S(15, 10));
    EQ(n->current, piano); EQ(n->overdue, false); EQ(n->upcoming[0], desk);

    n = at(p, S(15, 35));   /* piano not done: it stays in front of Tidy Desk */
    EQ(n->current, piano); EQ(n->overdue, true); EQ(n->upcoming[0], desk); EQ(n->nstill, 0);
    EQ(n->reserve.win[AFTER_SNACK].original_start, S(15, 50)); EQ(n->reserve.win[AFTER_SNACK].start, S(15, 55));   /* the next free time pays */

    n = at(p, S(15, 45));   /* two must-finish tasks late, Snack's time has come */
    EQ(n->current, piano); EQ(n->overdue, true);
    EQ(n->nstill, 1); EQ(n->still[0], desk);
    EQ(n->upcoming[0], snack);
    EQ(n->reserve.win[AFTER_SNACK].start, S(16, 5)); EQ(n->reserve.win[AFTER_SNACK].end, S(16, 15));   /* 15 minutes late, counted once */
    EQ(n->reserve.free_reserve, true);
    EQ(n->reserve.reserve_total, (25 + 30 + 75) * 60); EQ(n->reserve.reserve_remaining, (10 + 30 + 75) * 60);
    EQ(n->reserve.loss[snack], 0);   /* Snack isn't "skip if needed": it keeps its ten minutes */

    p->tasks[piano].done_at = S(15, 40);
    n = at(p, S(15, 42));   /* piano done late; now Tidy Desk is the late one */
    EQ(n->current, desk); EQ(n->overdue, true); EQ(n->nstill, 0); EQ(n->upcoming[0], snack);
    EQ(n->reserve.win[AFTER_SNACK].start, S(16, 2));

    p->tasks[desk].done_at = S(15, 44);
    n = at(p, S(15, 45));
    EQ(n->current, snack); EQ(n->overdue, false); EQ(n->nstill, 0);
    EQ(n->reserve.win[AFTER_SNACK].start, S(16, 4));   /* 14 minutes gone for good */
    n = at(p, S(16, 0));    /* in the free time the worm ate: no free time yet */
    EQ(n->current, -1); EQ(n->free, false);
    n = at(p, S(16, 6));
    EQ(n->free, true); EQ(n->free_total, 11 * 60); EQ(n->free_remaining, 9 * 60);
    sweep(p);
    free(p);
}

static void t_what_gives_way(void)
{
    /* no free time at all: "skip if needed" goes first (fun time is that unless told otherwise),
     * then "shorten if needed" down to its least, and a meal never */
    day_plan_t *p = parse("{\"child\":{},\"tasks\":["
                          "{\"id\":\"must\",\"start\":\"15:00\",\"end\":\"15:30\",\"important\":true},"
                          "{\"id\":\"skip\",\"start\":\"15:30\",\"end\":\"16:00\",\"late\":\"skip\"},"
                          "{\"id\":\"shorten\",\"start\":\"16:00\",\"end\":\"16:30\",\"late\":\"shorten\",\"min\":10},"
                          "{\"id\":\"fun\",\"start\":\"16:30\",\"end\":\"17:00\",\"fun\":true},"
                          "{\"id\":\"dinner\",\"start\":\"17:00\",\"end\":\"17:30\",\"system\":\"dinner\"}]}");
    const logic_now_t *n = at(p, S(15, 50));   /* 20 minutes late */
    EQ(n->current, 0); EQ(n->overdue, true);
    EQ(n->reserve.loss[1], 20 * 60); EQ(n->reserve.loss[2], 0); EQ(n->reserve.loss[3], 0); EQ(n->reserve.loss[4], 0); EQ(n->reserve.loss[0], 0);
    EQ(n->start[1], M(15, 50));   /* it starts later, and still ends at 16:00 */
    EQ(n->reserve.free_reserve, false); EQ(n->reserve.reserve_task, 1);
    EQ(n->reserve.reserve_total, 30 * 60); EQ(n->reserve.reserve_remaining, 10 * 60);

    n = at(p, S(16, 20));   /* 50 minutes late: the fun time at 16:30 goes before the "shorten" task at 16:00 */
    EQ(n->reserve.loss[1], 30 * 60); EQ(n->reserve.loss[3], 20 * 60); EQ(n->reserve.loss[2], 0); EQ(n->reserve.loss[4], 0);
    EQ(n->start[3], M(16, 50));
    EQ(n->reserve.reserve_task, 3);

    p->tasks[0].done_at = S(15, 50);   /* done 20 minutes late */
    n = at(p, S(16, 10));
    EQ(n->reserve.loss[1], 20 * 60); EQ(n->reserve.loss[3], 0);
    EQ(n->current, 2); EQ(n->overdue, false);
    free(p);

    /* free time pays before any task does */
    p = parse("{\"child\":{},\"tasks\":["
              "{\"id\":\"must\",\"start\":\"15:00\",\"end\":\"15:30\",\"important\":true},"
              "{\"id\":\"skip\",\"start\":\"15:45\",\"end\":\"16:15\",\"late\":\"skip\"}]}");
    n = at(p, S(15, 50));
    EQ(n->reserve.win[0].original_start, S(15, 30)); EQ(n->reserve.win[0].start, S(15, 45)); EQ(n->reserve.win[0].end, S(15, 45));
    EQ(n->reserve.loss[1], 5 * 60); EQ(n->start[1], M(15, 50));
    free(p);

    /* "shorten" never under its least; a must-finish task and a meal give nothing */
    p = parse("{\"child\":{},\"tasks\":["
              "{\"id\":\"must\",\"start\":\"15:00\",\"end\":\"15:30\",\"important\":true},"
              "{\"id\":\"shorten\",\"start\":\"15:30\",\"end\":\"16:00\",\"late\":\"shorten\",\"min\":10},"
              "{\"id\":\"must2\",\"start\":\"16:00\",\"end\":\"16:30\",\"important\":true,\"late\":\"skip\"},"
              "{\"id\":\"dinner\",\"start\":\"16:30\",\"end\":\"17:00\",\"system\":\"dinner\"}]}");
    n = at(p, S(15, 58));
    EQ(n->reserve.loss[1], 20 * 60); EQ(n->start[1], M(15, 50)); EQ(n->reserve.loss[2], 0); EQ(n->reserve.loss[3], 0);
    sweep(p);
    free(p);
}

/* ================================================================ logic.c: tasks that wait for the button */
static void t_waits_for_the_button(void)
{
    day_plan_t *p = parse("{\"child\":{},\"tasks\":["
                          "{\"id\":\"tv\",\"start\":\"16:00\",\"end\":\"16:30\",\"needs_start\":true},"
                          "{\"id\":\"tidy\",\"start\":\"16:30\",\"end\":\"16:45\"},"
                          "{\"id\":\"dinner\",\"start\":\"18:00\",\"end\":\"18:45\",\"system\":\"dinner\"}]}");
    const logic_now_t *n = at(p, S(15, 50));
    EQ(n->waiting[0], false); EQ(n->run_start[0], -1); EQ(n->eff_end[0], M(16, 30));

    n = at(p, S(16, 10));   /* not started: it waits, and keeps its full half hour from now */
    EQ(n->current, 0); EQ(n->waiting[0], true); EQ(n->run_start[0], M(16, 10)); EQ(n->eff_end[0], M(16, 40)); EQ(n->overdue, false);
    EQ(logic_minutes_left(n, p, 0, S(16, 10)), 30);
    EQ(logic_run_remaining(n, p, 0, S(16, 10)), 30 * 60);

    p->tasks[0].started_at = S(16, 20);   /* started 20 minutes in */
    n = at(p, S(16, 35));
    EQ(n->current, 0); EQ(n->waiting[0], false); EQ(n->run_start[0], M(16, 20)); EQ(n->eff_end[0], M(16, 50));
    EQ(logic_run_remaining(n, p, 0, S(16, 35)), 15 * 60);
    EQ(logic_minutes_left(n, p, 0, S(16, 35)), 15);
    EQ(n->missed[1], true);   /* Tidy (16:30 to 16:45) was run over whole: "didn't get to it" */
    n = at(p, S(16, 52));
    EQ(n->current, -1);       /* its window is over; the missed row doesn't come back */
    EQ(n->upcoming[0], 2);
    sweep(p);
    free(p);

    /* a meal in the way pauses it */
    p = parse("{\"child\":{},\"tasks\":["
              "{\"id\":\"tv\",\"start\":\"17:45\",\"end\":\"18:15\",\"needs_start\":true,\"started_at\":\"17:50\"},"
              "{\"id\":\"dinner\",\"start\":\"18:00\",\"end\":\"18:45\",\"system\":\"dinner\"},"
              "{\"id\":\"bedtime\",\"start\":\"20:00\",\"end\":\"21:00\",\"system\":\"bedtime\"}]}");
    n = at(p, S(17, 55));
    EQ(n->current, 0); EQ(n->paused, -1); EQ(n->eff_end[0], M(19, 5));   /* 30 minutes of its own, and dinner's 45 */
    n = at(p, S(18, 10));
    EQ(n->current, 1); EQ(n->paused, 0);
    EQ(logic_run_remaining(n, p, 0, S(18, 10)), 20 * 60);   /* the clock stood still for dinner */
    n = at(p, S(18, 50));
    EQ(n->current, 0); EQ(n->paused, -1); EQ(n->overdue, false);
    EQ(logic_run_remaining(n, p, 0, S(18, 50)), 15 * 60);
    n = at(p, S(19, 6));
    EQ(n->current, -1);
    sweep(p);
    free(p);
}

/* ================================================================ logic.c: the morning starts when the child does */
static void same_as_planned(const day_plan_t *p)
{
    for (int i = 0; i < p->ntasks; i++) { EQ(p->tasks[i].start, p->tasks[i].plan_start); EQ(p->tasks[i].end, p->tasks[i].plan_end); }
}

static void t_morning_rows(void)
{
    day_plan_t *p = demo("school-day.json");
    int until = 0;
    EQ(logic_morning_wake(p, &until), 0);
    EQ(until, M(8, 30));   /* School holds its time */
    EQ(logic_in_morning(p, 0), false);   /* Wake Up itself is not "after Wake Up" */
    EQ(logic_in_morning(p, ix(p, "dress")), true);
    EQ(logic_in_morning(p, ix(p, "breakfast")), true);
    EQ(logic_in_morning(p, ix(p, "teeth-am")), true);
    EQ(logic_in_morning(p, ix(p, "school")), false);
    EQ(logic_in_morning(p, ix(p, "snack")), false);
    EQ(logic_in_morning(p, -1), false);
    EQ(logic_in_morning(p, p->ntasks), false);
    EQ(logic_in_morning(p, 1000), false);
    free(p);

    p = parse("{\"child\":{},\"tasks\":[{\"id\":\"wake\",\"start\":\"07:00\",\"end\":\"07:15\",\"system\":\"wake\"},{\"id\":\"play\",\"start\":\"09:00\",\"end\":\"10:00\"}]}");
    EQ(logic_morning_wake(p, &until), 0);
    EQ(until, 24 * 60);   /* nothing holds its time: the whole day */
    free(p);
}

static void t_morning_up_on_time(void)
{
    day_plan_t *p = demo("school-day.json");
    logic_morning(p, M(6, 50));   /* up before the alarm */
    same_as_planned(p);
    logic_morning(p, M(7, 0));    /* up on the dot */
    same_as_planned(p);
    free(p);
}

static void t_morning_up_late(void)
{
    day_plan_t *p = demo("school-day.json");
    int wake = 0, dress = ix(p, "dress"), breakfast = ix(p, "breakfast"), teeth = ix(p, "teeth-am");

    /* ten minutes late: everything still fits before School, each row at its full length */
    logic_morning(p, M(7, 10));
    EQ(p->tasks[wake].start, M(7, 10)); EQ(p->tasks[wake].end, M(7, 25));
    EQ(p->tasks[dress].start, M(7, 25)); EQ(p->tasks[dress].end, M(7, 40));
    EQ(p->tasks[breakfast].start, M(7, 40)); EQ(p->tasks[breakfast].end, M(8, 10));
    EQ(p->tasks[teeth].start, M(8, 10)); EQ(p->tasks[teeth].end, M(8, 20));
    EQ(p->tasks[ix(p, "school")].start, M(8, 30));
    EQ(p->tasks[wake].plan_start, M(7, 0));   /* the plan's own times are remembered */
    const logic_now_t *n = at(p, S(7, 12));
    EQ(n->current, wake); EQ(n->wake, M(7, 0));   /* the wake-up time itself hasn't moved */

    /* 50 minutes late: 40 minutes for 70 minutes of morning; every row gives up the same share */
    logic_morning(p, M(7, 50));
    EQ(p->tasks[wake].start, M(7, 50));
    EQ(p->tasks[teeth].end, M(8, 30));   /* over exactly when School starts */
    int sum = 0;
    for (int i = wake; i <= teeth; i++) {
        int len = p->tasks[i].end - p->tasks[i].start;
        sum += len;
        CHECK(len >= 5);                                             /* none under five minutes */
        CHECK(len < p->tasks[i].plan_end - p->tasks[i].plan_start);  /* each gave something */
        if (i > wake) EQ(p->tasks[i].start, p->tasks[i - 1].end);    /* one after the other */
    }
    EQ(sum, 40);
    CHECK(p->tasks[breakfast].end - p->tasks[breakfast].start > p->tasks[teeth].end - p->tasks[teeth].start);   /* the long row stays the long one */
    sweep(p);

    /* 8 minutes left for four rows: a minute or two each, still all four */
    logic_morning(p, M(8, 22));
    sum = 0;
    for (int i = wake; i <= teeth; i++) { int len = p->tasks[i].end - p->tasks[i].start; sum += len; CHECK(len >= 1); if (i > wake) EQ(p->tasks[i].start, p->tasks[i - 1].end); }
    EQ(sum, 8);
    EQ(p->tasks[teeth].end, M(8, 30));

    /* and it starts from the plan's times every call: on time again, the plan again */
    logic_morning(p, M(7, 0));
    same_as_planned(p);
    free(p);
}

static void t_morning_too_late(void)
{
    day_plan_t *p = demo("school-day.json");
    logic_morning(p, M(7, 50));   /* (a squeezed morning first: too late must undo it) */
    logic_morning(p, M(8, 28));   /* two minutes for four rows: the morning is over */
    same_as_planned(p);
    logic_morning(p, M(7, 50));
    logic_morning(p, M(8, 30));   /* School has started */
    same_as_planned(p);
    logic_morning(p, M(7, 50));
    logic_morning(p, M(11, 0));
    same_as_planned(p);
    const logic_now_t *n = at(p, S(11, 0));
    EQ(n->current, ix(p, "school"));
    free(p);
}

static void t_morning_after_wake_up_is_done(void)
{
    day_plan_t *p = demo("school-day.json");
    int dress = ix(p, "dress"), breakfast = ix(p, "breakfast"), teeth = ix(p, "teeth-am");
    /* up at 7:20, Wake Up ticked at 7:40: what is left runs from 7:40 */
    p->tasks[0].done_at = S(7, 40);
    logic_morning(p, M(7, 20));
    EQ(p->tasks[0].start, M(7, 0)); EQ(p->tasks[0].end, M(7, 40));   /* its row runs until then: the wait is not free time */
    EQ(p->tasks[dress].start, M(7, 40));
    EQ(p->tasks[teeth].end, M(8, 30));
    EQ(p->tasks[breakfast].start, p->tasks[dress].end); EQ(p->tasks[teeth].start, p->tasks[breakfast].end);
    const logic_now_t *n = at(p, S(7, 41));
    EQ(n->current, dress); EQ(n->free, false);
    /* done rows keep out of it */
    p->tasks[dress].done_at = S(7, 45);
    logic_morning(p, M(7, 20));
    EQ(p->tasks[dress].start, M(7, 15));   /* a done row is left at the plan's time */
    EQ(p->tasks[breakfast].start, M(7, 40)); EQ(p->tasks[breakfast].end, M(8, 10)); EQ(p->tasks[teeth].start, M(8, 10)); EQ(p->tasks[teeth].end, M(8, 20));
    free(p);
}

static void t_morning_odd_days(void)
{
    /* no Wake Up row: nothing to move */
    day_plan_t *p = parse("{\"child\":{},\"tasks\":[{\"id\":\"a\",\"start\":\"07:00\",\"end\":\"07:30\"},{\"id\":\"school\",\"start\":\"08:30\",\"end\":\"15:00\",\"system\":\"school\"}]}");
    logic_morning(p, M(7, 20));
    same_as_planned(p);
    free(p);
    /* Wake Up and then School at once */
    p = parse("{\"child\":{},\"tasks\":[{\"id\":\"wake\",\"start\":\"07:00\",\"end\":\"07:15\",\"system\":\"wake\"},{\"id\":\"school\",\"start\":\"07:15\",\"end\":\"15:00\",\"system\":\"school\"}]}");
    logic_morning(p, M(7, 5));
    EQ(p->tasks[0].start, M(7, 5)); EQ(p->tasks[0].end, M(7, 15)); EQ(p->tasks[1].start, M(7, 15));
    free(p);
    /* a morning with nothing after it that holds its time: it just moves */
    p = parse("{\"child\":{},\"tasks\":[{\"id\":\"wake\",\"start\":\"09:00\",\"end\":\"09:15\",\"system\":\"wake\"},{\"id\":\"play\",\"start\":\"09:15\",\"end\":\"10:00\"}]}");
    logic_morning(p, M(11, 0));
    EQ(p->tasks[0].start, M(11, 0)); EQ(p->tasks[1].start, M(11, 15)); EQ(p->tasks[1].end, M(12, 0));
    logic_morning(p, M(23, 50));   /* ten minutes of day left for an hour of morning */
    EQ(p->tasks[1].end, 24 * 60);
    sweep(p);
    free(p);
    /* forty rows of morning, an hour late */
    sb_t b = { 0 };
    sb(&b, "{\"child\":{},\"tasks\":[{\"id\":\"wake\",\"start\":\"06:00\",\"end\":\"06:05\",\"system\":\"wake\"}");
    for (int i = 1; i < 39; i++) sb(&b, ",{\"id\":\"m%d\",\"start\":\"%02d:%02d\",\"end\":\"%02d:%02d\"}", i, (360 + i * 5) / 60, (i * 5) % 60, (365 + i * 5) / 60, (5 + i * 5) % 60);
    sb(&b, ",{\"id\":\"school\",\"start\":\"09:15\",\"end\":\"15:00\",\"system\":\"school\"}]}");
    p = parse(b.s);
    EQ(p->ntasks, 40);
    for (int up = M(5, 50); up <= M(9, 20); up++) {
        logic_morning(p, up);
        for (int i = 0; i < p->ntasks; i++) {
            CHECK(p->tasks[i].end > p->tasks[i].start);
            CHECK(i == 0 || p->tasks[i].start >= p->tasks[i - 1].end);
        }
        EQ(p->tasks[39].start, M(9, 15));
        CHECK(p->tasks[38].end <= M(9, 15));
    }
    free(p);
    free(b.s);
}

/* ================================================================ logic.c: "next now" */
static void t_can_pull(void)
{
    day_plan_t *p = demo("school-day.json");
    int32_t now = S(15, 5);
    EQ(logic_can_pull(p, ix(p, "snack"), now), true);
    EQ(logic_can_pull(p, ix(p, "homework"), now), true);
    EQ(logic_can_pull(p, ix(p, "piano"), now), true);
    EQ(logic_can_pull(p, ix(p, "soccer"), now), false);    /* an event */
    EQ(logic_can_pull(p, ix(p, "dinner"), now), false);    /* a meal after the morning */
    EQ(logic_can_pull(p, ix(p, "bedtime"), now), false);
    EQ(logic_can_pull(p, ix(p, "school"), S(7, 5)), false);
    EQ(logic_can_pull(p, ix(p, "teeth-am"), now), false);  /* already behind us */
    EQ(logic_can_pull(p, ix(p, "snack"), S(15, 15)), false);   /* it is on now */
    EQ(logic_can_pull(p, -1, now), false);
    /* in the morning breakfast can be: Done on Wake Up starts it */
    EQ(logic_can_pull(p, ix(p, "breakfast"), S(7, 5)), true);
    EQ(logic_can_pull(p, ix(p, "dress"), S(7, 5)), true);
    p->tasks[ix(p, "snack")].done_at = S(15, 2);
    EQ(logic_can_pull(p, ix(p, "snack"), now), false);     /* done */
    p->tasks[ix(p, "homework")].started_at = S(15, 3);
    EQ(logic_can_pull(p, ix(p, "homework"), now), false);  /* started already */
    p->tasks[ix(p, "piano")].fixed = true;
    EQ(logic_can_pull(p, ix(p, "piano"), now), false);     /* a set-time task */
    free(p);
}

static void t_pull_forward(void)
{
    day_plan_t *p = demo("school-day.json");
    /* 15:05, in the free time after school: "next now" on Snack (15:15 to 15:40) */
    logic_pull_forward(p, ix(p, "snack"), S(15, 5));
    const day_task_t *snack = &p->tasks[ix(p, "snack")], *hw = &p->tasks[ix(p, "homework")], *soccer = &p->tasks[ix(p, "soccer")];
    EQ(snack->start, M(15, 5)); EQ(snack->end, M(15, 30)); EQ(snack->started_at, S(15, 5));
    EQ(snack->plan_start, M(15, 15));
    /* Homework behind it moves up the same ten minutes; the event stays put, and all behind it */
    EQ(hw->start, M(15, 30)); EQ(hw->end, M(15, 50)); EQ(hw->started_at, -1);
    EQ(soccer->start, M(16, 0)); EQ(soccer->end, M(17, 30));
    EQ(p->tasks[ix(p, "dinner")].start, M(18, 0));
    EQ(p->tasks[ix(p, "piano")].start, M(18, 45));
    for (int i = 1; i < p->ntasks; i++) CHECK(p->tasks[i - 1].start <= p->tasks[i].start);
    const logic_now_t *n = at(p, S(15, 6));
    EQ(n->current, ix(p, "snack")); EQ(n->free, false);
    EQ(logic_minutes_left(n, p, n->current, S(15, 6)), 24);
    n = at(p, S(15, 55));   /* the ten minutes won are free time before the event */
    EQ(n->current, -1); EQ(n->free, true); EQ(n->free_remaining, 5 * 60);
    sweep(p);

    /* what can't be pulled is left exactly as it was */
    day_plan_t *q = demo("school-day.json"), *r = demo("school-day.json");
    logic_pull_forward(q, ix(q, "soccer"), S(15, 5));
    logic_pull_forward(q, ix(q, "dinner"), S(15, 5));
    logic_pull_forward(q, ix(q, "teeth-am"), S(15, 5));
    logic_pull_forward(q, -1, S(15, 5));
    CHECK(!memcmp(q, r, sizeof *q));
    free(q);
    free(r);
    free(p);
}

static void t_pull_forward_in_the_morning(void)
{
    day_plan_t *p = demo("school-day.json");
    /* Wake Up done at 7:05 and "next now": Get Dressed starts, breakfast and teeth move up behind it */
    p->tasks[0].done_at = S(7, 5);
    logic_pull_forward(p, ix(p, "dress"), S(7, 5));
    EQ(p->tasks[ix(p, "dress")].start, M(7, 5)); EQ(p->tasks[ix(p, "dress")].end, M(7, 20)); EQ(p->tasks[ix(p, "dress")].started_at, S(7, 5));
    EQ(p->tasks[ix(p, "breakfast")].start, M(7, 20)); EQ(p->tasks[ix(p, "breakfast")].end, M(7, 50));
    EQ(p->tasks[ix(p, "teeth-am")].start, M(7, 50)); EQ(p->tasks[ix(p, "teeth-am")].end, M(8, 0));
    EQ(p->tasks[ix(p, "school")].start, M(8, 30));   /* School holds its time */
    for (int i = 1; i < p->ntasks; i++) CHECK(p->tasks[i - 1].start <= p->tasks[i].start);
    const logic_now_t *n = at(p, S(7, 6));
    EQ(n->current, ix(p, "dress"));
    free(p);
}

static void t_pull_forward_chain(void)
{
    /* a gap in the chain soaks the move up: rows after the gap stay; a done row is stepped over;
     * a started row stops it */
    day_plan_t *p = parse("{\"child\":{},\"tasks\":["
                          "{\"id\":\"a\",\"start\":\"10:00\",\"end\":\"10:20\"},"
                          "{\"id\":\"b\",\"start\":\"10:20\",\"end\":\"10:40\",\"done_at\":\"09:00\"},"
                          "{\"id\":\"c\",\"start\":\"10:40\",\"end\":\"11:00\"},"
                          "{\"id\":\"d\",\"start\":\"11:05\",\"end\":\"11:30\"},"
                          "{\"id\":\"e\",\"start\":\"11:30\",\"end\":\"12:00\",\"started_at\":\"09:30\"},"
                          "{\"id\":\"f\",\"start\":\"12:00\",\"end\":\"12:30\"}]}");
    logic_pull_forward(p, 0, S(9, 50));
    EQ(p->tasks[ix(p, "a")].start, M(9, 50)); EQ(p->tasks[ix(p, "a")].end, M(10, 10));
    EQ(p->tasks[ix(p, "b")].start, M(10, 20));   /* done: left where it was */
    EQ(p->tasks[ix(p, "c")].start, M(10, 30)); EQ(p->tasks[ix(p, "c")].end, M(10, 50));
    EQ(p->tasks[ix(p, "d")].start, M(10, 55)); EQ(p->tasks[ix(p, "d")].end, M(11, 20));
    EQ(p->tasks[ix(p, "e")].start, M(11, 30));   /* started by the child: stays */
    EQ(p->tasks[ix(p, "f")].start, M(12, 0));
    for (int i = 1; i < p->ntasks; i++) CHECK(p->tasks[i - 1].start <= p->tasks[i].start);
    sweep(p);
    free(p);
}

/* ================================================================ the list */
typedef struct { const char *name; void (*fn)(void); const char *xfail; } test_t;
static const test_t TESTS[] = {
    { "hhmm", t_hhmm, NULL },
    { "hhmm_past_midnight", t_hhmm_past_midnight,
      NULL },   /* was a known bug: fixed 2026-12-18 */
    { "hhmm_too_many_digits", t_hhmm_too_many_digits,
      NULL },   /* was a known bug: fixed 2026-12-18 */
    { "parse_school_day", t_parse_school_day, NULL },
    { "parse_running_late", t_parse_running_late, NULL },
    { "parse_all_demo_days", t_parse_all_demo_days, NULL },
    { "parse_fields", t_parse_fields, NULL },
    { "too_many_of_everything", t_too_many, NULL },
    { "too_long_text_everywhere", t_too_long, NULL },
    { "huge_numbers", t_huge_numbers,
      NULL },   /* was a known bug: fixed 2026-12-18 */
    { "not_a_plan", t_not_a_plan, NULL },
    { "missing_fields", t_missing_fields, NULL },
    { "broken_fields", t_broken_fields, NULL },
    { "steps_that_are_not_steps", t_steps_that_are_not_steps,
      NULL },   /* was a known bug: fixed 2026-12-18 */
    { "same_id_twice", t_same_id_twice, NULL },
    { "cut_short_anywhere", t_cut_short_anywhere, NULL },
    { "bytes_changed", t_bytes_changed, NULL },
    { "sort_and_find", t_sort_and_find, NULL },
    { "school_day_through_the_day", t_school_day_through_the_day, NULL },
    { "done_early_frees_the_rest", t_done_early_frees_the_rest, NULL },
    { "drowsy_before_bed", t_drowsy_before_bed, NULL },
    { "straight_to_bed", t_straight_to_bed, NULL },
    { "ends_at_midnight", t_ends_at_midnight, NULL },
    { "must_finish_runs_late", t_must_finish_runs_late, NULL },
    { "running_late_day", t_running_late_day, NULL },
    { "what_gives_way", t_what_gives_way, NULL },
    { "waits_for_the_button", t_waits_for_the_button, NULL },
    { "morning_rows", t_morning_rows, NULL },
    { "morning_up_on_time", t_morning_up_on_time, NULL },
    { "morning_up_late", t_morning_up_late, NULL },
    { "morning_too_late", t_morning_too_late, NULL },
    { "morning_after_wake_up_is_done", t_morning_after_wake_up_is_done, NULL },
    { "morning_odd_days", t_morning_odd_days, NULL },
    { "can_pull", t_can_pull, NULL },
    { "pull_forward", t_pull_forward, NULL },
    { "pull_forward_in_the_morning", t_pull_forward_in_the_morning, NULL },
    { "pull_forward_chain", t_pull_forward_chain, NULL },
};
#define NTESTS ((int)(sizeof TESTS / sizeof TESTS[0]))

/*   tests --list            one line a test: name, a tab, its XFAIL note (or nothing)
 *   tests NAME [DEMO_DIR]   run one; exit 0 when every check held */
int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && !strcmp(argv[1], "--list")) {
        for (int i = 0; i < NTESTS; i++) printf("%s\t%s\n", TESTS[i].name, TESTS[i].xfail ? TESTS[i].xfail : "");
        return 0;
    }
    if (argc < 2) { printf("usage: tests --list | tests NAME [DEMO_DIR]   (python device/tests/run.py runs them all)\n"); return 2; }
    if (argc > 2) demo_dir = argv[2];
    for (int i = 0; i < NTESTS; i++) {
        if (strcmp(TESTS[i].name, argv[1])) continue;
        TESTS[i].fn();
        return fails ? 1 : 0;
    }
    printf("no test called %s\n", argv[1]);
    return 2;
}
