/*
 * The MyToki HAL (device/app/hal.h) on the Waveshare ESP32-S3-Touch-AMOLED-1.75C.
 *
 *  - time:    SNTP once Wi-Fi is up, the server's Date header as a fallback, and the
 *             firmware's build time if neither has arrived (so the demo runs offline).
 *  - plan:    GET CONFIG_MYTOKI_DAY_URL, or the built-in demo day when that's empty.
 *  - send:    POST to CONFIG_MYTOKI_EVENTS_URL; kept in NVS and retried while offline.
 *  - store:   NVS namespace "mytoki".
 *  - button:  CONFIG_MYTOKI_BUTTON_GPIO (BOOT, GPIO0, active low) until the shell's button exists.
 *  - sound:   simple chimes synthesised into the ES8311 speaker codec.
 *  - motion:  the board's QMI8658 accelerometer over I2C at 100 Hz (CONFIG_MYTOKI_IMU);
 *             the product's LIS2DH12 goes behind the same mytoki_motion() call.
 * Every call into the app (mytoki_*) happens with the LVGL lock held. The button and motion
 * are queued and handed to the app from an LVGL timer, so they run on LVGL's own (big) stack.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <stdatomic.h>
#include <sys/time.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "nvs_flash.h"
#include "esp_partition.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "nvs.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_lcd_panel_io.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "lvgl.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_freertos_hooks.h"
#include "cJSON.h"
#include "mp3dec.h"
#include "hal.h"
#include "mytoki.h"
#include "hal_esp32.h"

static const char *TAG = "mytoki-hal";

extern const char demo_day_start[] asm("_binary_school_day_json_start");
extern const char demo_day_end[] asm("_binary_school_day_json_end");

static nvs_handle_t nvs;
static volatile bool wifi_up;
static QueueHandle_t net_q, sound_q, input_q;
static atomic_int unsent_n;   /* events in the outbox or on their way to it: what the server has not taken */

typedef struct { int kind; char *json; } net_msg_t; /* kind 0: fetch the plan, 1: send, 2: just look up (net_nudge) */
typedef struct { int kind; float x, y, z; } input_t; /* kind 0: the check button, 1: a motion sample, 2: the Home button, 3: the only button, 4: a button let go */

/* ================================================================ app lock helpers */
static void with_lock_day(const char *json, size_t len)
{
    if (bsp_display_lock(-1) == ESP_OK) {
        mytoki_day_received(json, len);
        bsp_display_unlock();
    }
}

static void with_lock_fail(int reason)
{
    if (bsp_display_lock(-1) == ESP_OK) {
        mytoki_day_failed(reason);
        bsp_display_unlock();
    }
}

/* ================================================================ time */
static bool clock_is_set(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    return tm.tm_year + 1900 >= 2024;
}

static time_t utc_mktime(struct tm *t)
{
    /* days from civil (Howard Hinnant) */
    int y = t->tm_year + 1900, m = t->tm_mon + 1;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + t->tm_mday - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = era * 146097L + (long)doe - 719468L;
    return (time_t)(days * 86400L + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec);
}

/* "Tue, 06 Oct 2026 22:31:05 GMT" from the server, when SNTP hasn't answered yet */
static bool clock_from_http_date(const char *v)
{
    static const char *MON = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = { 0 };
    struct tm t = { 0 };
    if (sscanf(v, "%*3s, %d %3s %d %d:%d:%d", &t.tm_mday, mon, &t.tm_year, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return false;
    const char *p = strstr(MON, mon);
    if (!p) return false;
    t.tm_mon = (int)(p - MON) / 3;
    t.tm_year -= 1900;
    struct timeval tv = { .tv_sec = utc_mktime(&t) };
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "clock set from the server: %s", v);
    return true;
}

/* The firmware's build time: better than 1970 for a demo with no network. CONFIG_MYTOKI_DEMO_TIME
 * moves it to another time of day. */
static void clock_from_build(void)
{
    static const char *MON = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = { 0 };
    struct tm t = { 0 };
    sscanf(__DATE__, "%3s %d %d", mon, &t.tm_mday, &t.tm_year);
    sscanf(__TIME__, "%d:%d:%d", &t.tm_hour, &t.tm_min, &t.tm_sec);
    int h, m;
    if (sscanf(CONFIG_MYTOKI_DEMO_TIME, "%d:%d", &h, &m) == 2) { t.tm_hour = h; t.tm_min = m; t.tm_sec = 0; }
    t.tm_mon = (int)(strstr(MON, mon) - MON) / 3;
    t.tm_year -= 1900;
    t.tm_isdst = -1;
    struct timeval tv = { .tv_sec = mktime(&t) };
    settimeofday(&tv, NULL);
}

void hal_time_now(hal_time_t *out)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm;
    localtime_r(&tv.tv_sec, &tm);
    out->year = tm.tm_year + 1900;
    out->month = tm.tm_mon + 1;
    out->day = tm.tm_mday;
    out->hour = tm.tm_hour;
    out->minute = tm.tm_min;
    out->second = tm.tm_sec;
    out->ms = (int)(tv.tv_usec / 1000);
    out->weekday = tm.tm_wday;
}

/* ================================================================ storage */
/* Saved a moment later, by a task of its own: the app saves from the screen's thread on every step
 * ticked and every Done, and a write to flash there held the picture still. hal_store_set only notes
 * the newest value for its key (in PSRAM) and returns; mytoki-store writes what has been noted about
 * half a second later, all of it with one commit, so a key set several times in that half second is
 * written once. hal_store_get answers with a value still waiting. A restart this code makes
 * (esp_restart: store_flush runs first) loses nothing; the power going, a crash or the watchdog can
 * lose what was set in the last second or so (the half second, and the write itself), never more, and
 * never half a value (the store writes a whole value or keeps the old one). */
#define STORE_SLOTS 12
#define STORE_WAIT_MS 500
typedef struct {
    char key[16];    /* "" : free (the store's keys are 15 letters at most) */
    char *val;       /* the newest value, waiting to be written (PSRAM) */
    char *writing;   /* the one being written right now: still the answer until val replaces it */
} store_slot_t;
static store_slot_t store_slot[STORE_SLOTS];
static SemaphoreHandle_t store_mx;   /* the table above: held for a copy at most, never during a write */
static SemaphoreHandle_t store_io;   /* one writer at a time (the task, or a flush before a restart) */
static TaskHandle_t store_th;
static atomic_int store_waiting;     /* values noted and not yet picked up by a writer */

static void store_now(const char *key, const char *value)
{
    if (nvs_set_str(nvs, key, value) == ESP_OK) nvs_commit(nvs);
    else ESP_LOGW(TAG, "could not save %s", key);
}

bool hal_store_get(const char *key, char *buf, size_t len)
{
    if (!nvs) return false;
    if (store_mx) {
        xSemaphoreTake(store_mx, portMAX_DELAY);
        for (int i = 0; i < STORE_SLOTS; i++) {
            const store_slot_t *s = &store_slot[i];
            if (!s->key[0] || strcmp(s->key, key)) continue;
            const char *v = s->val ? s->val : s->writing;
            bool fits = v && strlen(v) < len;   /* as the store itself: too long for buf is "not there" */
            if (fits) memcpy(buf, v, strlen(v) + 1);
            xSemaphoreGive(store_mx);
            return fits;
        }
        xSemaphoreGive(store_mx);
    }
    size_t n = len;
    return nvs_get_str(nvs, key, buf, &n) == ESP_OK;
}

void hal_store_set(const char *key, const char *value)
{
    if (!nvs) return;
    size_t n = strlen(value) + 1;
    /* (until its task runs, and without one, a value is written at once: nothing waits unwritten) */
    char *v = store_th && key[0] && strlen(key) < sizeof store_slot[0].key ? heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (v) {
        memcpy(v, value, n);
        xSemaphoreTake(store_mx, portMAX_DELAY);
        store_slot_t *s = NULL;
        for (int i = 0; i < STORE_SLOTS && !s; i++) if (store_slot[i].key[0] && !strcmp(store_slot[i].key, key)) s = &store_slot[i];
        for (int i = 0; i < STORE_SLOTS && !s; i++) if (!store_slot[i].key[0]) s = &store_slot[i];
        if (s) {
            if (!s->key[0]) snprintf(s->key, sizeof s->key, "%s", key);
            if (s->val) free(s->val);   /* written over before it was written: only the newest counts */
            else atomic_fetch_add(&store_waiting, 1);
            s->val = v;
        }
        xSemaphoreGive(store_mx);
        if (s) {
            xTaskNotifyGive(store_th);
            return;
        }
        free(v);
    }
    /* no room to note it (more keys waiting at once than the table holds, or no memory): written
     * here and now, as it always was. A key in the table is never written this way, so an older
     * waiting value can't land on top of a newer one. */
    store_now(key, value);
}

/* Everything noted, written: each value first, then one commit for all of them. */
static void store_write(void)
{
    if (!store_mx || !store_io) return;
    xSemaphoreTake(store_io, portMAX_DELAY);
    bool wrote = false;
    for (int i = 0; i < STORE_SLOTS; i++) {
        store_slot_t *s = &store_slot[i];
        xSemaphoreTake(store_mx, portMAX_DELAY);
        char *v = s->val;
        if (v) { s->writing = v; s->val = NULL; atomic_fetch_sub(&store_waiting, 1); }
        xSemaphoreGive(store_mx);
        if (!v) continue;
        /* (the key stays put while .writing is set: only this function frees a slot) */
        if (nvs_set_str(nvs, s->key, v) == ESP_OK) wrote = true;
        else ESP_LOGW(TAG, "could not save %s", s->key);
        xSemaphoreTake(store_mx, portMAX_DELAY);
        s->writing = NULL;
        if (!s->val) s->key[0] = 0;
        xSemaphoreGive(store_mx);
        free(v);
    }
    if (wrote) nvs_commit(nvs);
    xSemaphoreGive(store_io);
}

/* Before a restart (esp_restart calls it): nothing noted is left behind. */
static void store_flush(void) { store_write(); }

static void store_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!atomic_load(&store_waiting)) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(STORE_WAIT_MS));   /* what else is set in this half second goes with it */
        ulTaskNotifyTake(pdTRUE, 0);
        store_write();
    }
}

/* ================================================================ misc */
uint32_t hal_random_u32(void) { return esp_random(); }
bool hal_online(void) { return wifi_up; }

/* ================================================================ the battery */
/* The board's power chip (an AXP2101 on the shared I2C bus): its fuel gauge's percentage, and
 * whether a charger is plugged in. The net task reads it every 20 s. Without the chip, or without a
 * battery, MyToki reads full and unplugged, as before. */
#define AXP_ADDR 0x34
#define AXP_STATUS1 0x00      /* bit 5: a charger (VBUS) is in, bit 3: a battery is there */
#define AXP_CHIP_ID 0x03      /* reads 0x4A */
#define AXP_GAUGE_CTRL 0x18   /* bit 3: the fuel gauge on */
#define AXP_BAT_PERCENT 0xA4
static i2c_master_dev_handle_t axp;
static bool axp_tried;
static volatile int bat_percent = 100;
static volatile bool bat_plugged;

static bool axp_read(uint8_t reg, uint8_t *v) { return i2c_master_transmit_receive(axp, &reg, 1, v, 1, 50) == ESP_OK; }

/* Plugged in (the dock, a cable), the chip doesn't light-sleep: power doesn't matter then, and a
 * computer's USB port that goes idle let it sleep and stop answering (flashing failed until the
 * board was unplugged). The screen still goes dark as usual. */
static void plugged_hold(bool vbus)
{
#if CONFIG_PM_ENABLE
    static esp_pm_lock_handle_t lock;
    static bool held;
    if (!lock && esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "mytoki-plugged", &lock) != ESP_OK) return;
    if (vbus == held) return;
    if (vbus) esp_pm_lock_acquire(lock);
    else esp_pm_lock_release(lock);
    held = vbus;
#else
    (void)vbus;
#endif
}

static void power_poll(void)
{
    static int64_t next_us;
    if (esp_timer_get_time() < next_us) return;
    next_us = esp_timer_get_time() + 20 * 1000000LL;
    if (!axp_tried) {
        axp_tried = true;
        i2c_master_bus_handle_t bus = NULL;
        if (bsp_i2c_init() != ESP_OK || (bus = bsp_i2c_get_handle()) == NULL) return;
        i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = AXP_ADDR, .scl_speed_hz = 400000 };
        if (i2c_master_bus_add_device(bus, &cfg, &axp) != ESP_OK) { axp = NULL; return; }
        uint8_t id = 0, g = 0;
        if (!axp_read(AXP_CHIP_ID, &id) || id != 0x4A) {
            ESP_LOGW(TAG, "no AXP2101 (id 0x%02x): the battery reads full", id);
            i2c_master_bus_rm_device(axp);
            axp = NULL;
            return;
        }
        if (axp_read(AXP_GAUGE_CTRL, &g) && !(g & 0x08)) {
            uint8_t w[2] = { AXP_GAUGE_CTRL, (uint8_t)(g | 0x08) };
            i2c_master_transmit(axp, w, 2, 50);
        }
    }
    if (!axp) return;
    uint8_t s1 = 0, pct = 0;
    if (!axp_read(AXP_STATUS1, &s1)) return;
    bool battery = s1 & 0x08;
    bat_plugged = battery && (s1 & 0x20);
    plugged_hold(s1 & 0x20);
    if (!battery) bat_percent = 100;
    else if (axp_read(AXP_BAT_PERCENT, &pct) && pct <= 100) bat_percent = pct;
    static bool told;
    if (!told) { told = true; ESP_LOGI(TAG, "power: AXP2101, %s, %d%%%s", battery ? "a battery" : "no battery", bat_percent, bat_plugged ? ", charging" : ""); }
}

int hal_battery(void) { return bat_percent; }
bool hal_charging(void) { return bat_plugged; }
/* On its dock means on its charger: the enclosure's own dock pin does not exist yet, and a MyToki
 * charging at night is by the bed either way (the simulator's Docked box means the same). It used to
 * say "never docked", so the night clock never showed on a board (audit, 2026-12-17).
 * TODO: the dock's charger-detect pin once the enclosure exists. */
bool hal_docked(void) { return bat_plugged; }

/* The screen off when put down: dark, not drawing, and the panel itself asleep (Sleep In: a few
 * microamps instead of a lit panel at brightness 0). Back on: Sleep Out, the first frame is drawn
 * into it, and it lights once that's done and the panel has had its 120 ms, at the brightness last
 * asked for. Not the driver's own sleep: with a reset pin it goes to deep standby, and waking from
 * that reruns the panel's start-up (over a second, and a flash at full brightness). */
static uint8_t bright_want = 100;
static bool screen_dark, screen_waking;
static lv_timer_t *input_tmr;   /* the button and motion into the app (below): every 5 ms, 100 ms while dark */
static esp_lcd_panel_io_handle_t panel_io;
static int64_t panel_slept_us, panel_woke_us;
static bool wifi_started;
#define PANEL_SETTLE_US 120000   /* the CO5300 after Sleep In or Sleep Out */

void hal_esp32_set_panel_io(esp_lcd_panel_io_handle_t io) { panel_io = io; }

static void panel_cmd(uint8_t cmd)
{
    if (panel_io) esp_lcd_panel_io_tx_param(panel_io, (int)((0x02u << 24) | ((uint32_t)cmd << 8)), NULL, 0);   /* a QSPI write command */
}

static void wait_since(int64_t since_us, int64_t settle_us)
{
    int64_t left = settle_us - (esp_timer_get_time() - since_us);
    if (since_us && left > 0) vTaskDelay(pdMS_TO_TICKS((left + 999) / 1000));
}

/* While the screen is off the chip should sleep: the button, motion, touch and the app's input are
 * looked at less often (a touch or a pickup still wakes it within a tenth of a second), and the
 * radio wakes for every tenth beacon instead of each one. */
static void input_pace(bool dark)
{
    if (input_tmr) lv_timer_set_period(input_tmr, dark ? 100 : 5);
    if (wifi_started) esp_wifi_set_ps(dark ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
    for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i)) {
        lv_timer_t *t = lv_indev_get_read_timer(i);
        if (t) lv_timer_set_period(t, dark ? 100 : LV_DEF_REFR_PERIOD);   /* the touch is read this often */
    }
}
static int64_t look_next_us;   /* the quick look's next time (below): picked up, it looks at once */
static void wifi_hurry(void);  /* out of reach and waiting to try again (below): picked up, it tries at once */
static void net_nudge(void);   /* the net task looks up from its wait (below) */
void hal_set_brightness(uint8_t percent)
{
    bright_want = percent < 5 ? 5 : percent;
    if (!screen_dark) bsp_display_brightness_set(bright_want);
}
#ifdef CONFIG_MYTOKI_BENCH
bool hal_screen_sleeps(void) { return false; }   /* on the bench it lies on a desk, and must stay on */
#else
bool hal_screen_sleeps(void) { return true; }
#endif
bool hal_oled(void) { return true; }
static void screen_drawn(lv_event_t *e)
{
    (void)e;
    if (!screen_waking) return;
    screen_waking = false;
    screen_dark = false;
    wait_since(panel_woke_us, PANEL_SETTLE_US);
    panel_cmd(0x29);   /* Display On */
    bsp_display_brightness_set(bright_want);
}
void hal_screen(bool on)
{
    lv_display_t *d = lv_display_get_default();
    if (!d) return;
    static bool hooked;
    if (!hooked) { hooked = true; lv_display_add_event_cb(d, screen_drawn, LV_EVENT_REFR_READY, NULL); }
    if (!on) {
        bool was_waking = screen_waking;
        screen_dark = true;
        screen_waking = false;
        bsp_display_brightness_set(0);
        lv_display_enable_invalidation(d, false);
        if (was_waking) wait_since(panel_woke_us, PANEL_SETTLE_US);
        panel_cmd(0x28);   /* Display Off */
        panel_cmd(0x10);   /* Sleep In */
        panel_slept_us = esp_timer_get_time();
        input_pace(true);
        net_nudge();   /* a day waiting to be kept is written now, while there is nothing to draw */
        return;
    }
    if (!screen_dark || screen_waking) return;
    screen_waking = true;
    look_next_us = 0;
    wifi_hurry();
    wait_since(panel_slept_us, PANEL_SETTLE_US);   /* put down and picked up at once */
    panel_cmd(0x11);   /* Sleep Out: the frame is drawn into it while it settles */
    panel_woke_us = esp_timer_get_time();
    vTaskDelay(pdMS_TO_TICKS(10));
    input_pace(false);
    lv_display_enable_invalidation(d, true);
    lv_obj_invalidate(lv_display_get_screen_active(d));
    lv_obj_invalidate(lv_display_get_layer_top(d));
}

/* ================================================================ network */
/* kind 2: nothing to do but look up (the screen went dark: plan_cache_tick) */
static void net_nudge(void)
{
    net_msg_t m = { 2, NULL };
    if (net_q) xQueueSend(net_q, &m, 0);
}

void hal_request_day(void)
{
    net_msg_t m = { 0, NULL };
    xQueueSend(net_q, &m, 0);
}

void hal_send(const char *json)
{
    net_msg_t m = { 1, strdup(json) };
    if (!m.json) return;
    atomic_fetch_add(&unsent_n, 1);   /* from here on the server has not taken it (hal_unsent) */
    if (xQueueSend(net_q, &m, 0) != pdTRUE) { atomic_fetch_sub(&unsent_n, 1); free(m.json); }
}

typedef struct { char *buf; size_t len, cap; } body_t;

static char got_etag[84];          /* the day's ETag, as the last answer gave it */
static volatile bool clock_good;   /* SNTP, the server's Date, or kept through a reset: not the build time */

static esp_err_t on_http(esp_http_client_event_t *e)
{
    body_t *b = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "Date") && !clock_good && clock_from_http_date(e->header_value)) clock_good = true;
    if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "ETag")) snprintf(got_etag, sizeof got_etag, "%s", e->header_value);
    if (e->event_id == HTTP_EVENT_ON_DATA && b) {
        if (b->len + e->data_len + 1 > b->cap) {
            size_t cap = (b->len + e->data_len + 1) * 2;
            char *nb = realloc(b->buf, cap);
            if (!nb) return ESP_FAIL;
            b->buf = nb;
            b->cap = cap;
        }
        memcpy(b->buf + b->len, e->data, e->data_len);
        b->len += e->data_len;
        b->buf[b->len] = 0;
    }
    return ESP_OK;
}

/* One connection kept open to the server (the day plan every 30 s, and the events): a fresh secure
 * connection each time would cost the board a TLS handshake. Only the net task uses it. When the
 * server has closed it meanwhile, the request goes again on a new one (only then: a request that
 * failed on a fresh connection waits for the next try, so a struggling server isn't asked twice). */
static esp_http_client_handle_t conn;

/* rest: the database's REST API (the quick look), which takes the project's public key; anything
 * else is the mytoki-device function, which takes this handheld's own token. */
static esp_err_t http_once(const char *url, const char *post, const char *if_none_match, body_t *body, bool rest)
{
    if (!conn) {
        esp_http_client_config_t cfg = {
            .url = url,
            .event_handler = on_http,
            .timeout_ms = 10000,
            .crt_bundle_attach = esp_crt_bundle_attach,
            /* no TCP keep-alive: its probe every few seconds woke the radio for nothing; a connection
             * the server has closed meanwhile is simply made again (http, below) */
            .buffer_size_tx = 1536,   /* the quick look sends the public key twice (apikey, Authorization): 512 is too small */
        };
        conn = esp_http_client_init(&cfg);
        if (!conn) return ESP_FAIL;
    }
    char auth[400];
    snprintf(auth, sizeof auth, "Bearer %s", rest ? CONFIG_MYTOKI_ANON_KEY : CONFIG_MYTOKI_DEVICE_TOKEN);
    if (rest || CONFIG_MYTOKI_DEVICE_TOKEN[0]) esp_http_client_set_header(conn, "Authorization", auth);
    else esp_http_client_delete_header(conn, "Authorization");
    if (rest) esp_http_client_set_header(conn, "apikey", CONFIG_MYTOKI_ANON_KEY);
    else esp_http_client_delete_header(conn, "apikey");
    esp_http_client_set_url(conn, url);
    esp_http_client_set_user_data(conn, body);
    esp_http_client_set_method(conn, post ? HTTP_METHOD_POST : HTTP_METHOD_GET);
    if (post) esp_http_client_set_header(conn, "Content-Type", "application/json");
    else esp_http_client_delete_header(conn, "Content-Type");
    if (if_none_match) esp_http_client_set_header(conn, "If-None-Match", if_none_match);
    else esp_http_client_delete_header(conn, "If-None-Match");
    esp_http_client_set_post_field(conn, post, post ? (int)strlen(post) : 0);
    esp_err_t err = esp_http_client_perform(conn);
    if (err != ESP_OK) { esp_http_client_cleanup(conn); conn = NULL; }
    return err;
}

static int http(const char *url, const char *post, const char *if_none_match, body_t *body, bool rest)
{
    bool reused = conn != NULL;
    esp_err_t err = http_once(url, post, if_none_match, body, rest);
    if (err != ESP_OK && reused) {
        if (body) body->len = 0;
        err = http_once(url, post, if_none_match, body, rest);
    }
    return err == ESP_OK ? esp_http_client_get_status_code(conn) : -1;
}

/* What couldn't be sent yet, kept across restarts: each one under its own key in the store ("ob00" to
 * "ob31", as "<number>|<the event>"; the number says which came first). They used to be one list
 * under one key, written again whole for every event, and a list of more than about twenty no longer
 * fitted: the save failed without a word and a restart brought an older list back (audit, 2026-12-17). */
#define OUTBOX_MAX 32
typedef struct { uint32_t seq; char *json; uint8_t slot, tries, strikes; } out_t;
static out_t outbox[OUTBOX_MAX];
static int outbox_n;
static uint32_t outbox_seq;          /* the next event's number */
int hal_unsent(void) { return atomic_load(&unsent_n); }

static void outbox_keep(const out_t *o)
{
    if (!nvs) return;
    char key[8];
    snprintf(key, sizeof key, "ob%02u", (unsigned)o->slot);
    size_t n = strlen(o->json) + 12;
    char *v = malloc(n);
    if (!v) return;
    snprintf(v, n, "%u|%s", (unsigned)o->seq, o->json);
    if (nvs_set_str(nvs, key, v) == ESP_OK) nvs_commit(nvs);
    else ESP_LOGW(TAG, "could not keep an event for later");
    free(v);
}

/* A key no waiting event uses (there is always one: at most OUTBOX_MAX - 1 wait when this is asked). */
static uint8_t outbox_free_slot(void)
{
    for (uint8_t s = 0; s < OUTBOX_MAX; s++) {
        bool used = false;
        for (int i = 0; i < outbox_n && !used; i++) used = outbox[i].slot == s;
        if (!used) return s;
    }
    return 0;
}

static void outbox_drop(int i)
{
    char key[8];
    snprintf(key, sizeof key, "ob%02u", (unsigned)outbox[i].slot);
    if (nvs && nvs_erase_key(nvs, key) == ESP_OK) nvs_commit(nvs);
    free(outbox[i].json);
    memmove(outbox + i, outbox + i + 1, sizeof(out_t) * (size_t)(outbox_n - i - 1));
    outbox_n--;
    atomic_fetch_sub(&unsent_n, 1);
}

/* One more to send (hal_send counted it already). Full: the oldest gives way. */
static void outbox_add(char *json)
{
    if (outbox_n == OUTBOX_MAX) outbox_drop(0);
    outbox[outbox_n] = (out_t){ .seq = outbox_seq++, .json = json, .slot = outbox_free_slot() };
    outbox_keep(&outbox[outbox_n++]);
}

static int out_cmp(const void *a, const void *b)
{
    uint32_t x = ((const out_t *)a)->seq, y = ((const out_t *)b)->seq;
    return x < y ? -1 : x > y;
}

static void outbox_load(void)
{
    static char buf[3800];
    if (hal_store_get("outbox", buf, sizeof buf)) {
        /* the old single list, once: its events move into keys of their own */
        cJSON *a = cJSON_Parse(buf);
        const cJSON *it;
        cJSON_ArrayForEach(it, a) {
            if (!cJSON_IsString(it) || outbox_n >= OUTBOX_MAX) continue;
            char *j = strdup(it->valuestring);
            if (!j) break;
            outbox[outbox_n] = (out_t){ .seq = outbox_seq++, .json = j, .slot = (uint8_t)outbox_n };
            outbox_keep(&outbox[outbox_n++]);
        }
        cJSON_Delete(a);
        if (nvs && nvs_erase_key(nvs, "outbox") == ESP_OK) nvs_commit(nvs);
    } else {
        for (int k = 0; k < OUTBOX_MAX && nvs; k++) {
            char key[8];
            snprintf(key, sizeof key, "ob%02d", k);
            size_t n = sizeof buf;
            if (nvs_get_str(nvs, key, buf, &n) != ESP_OK) continue;
            char *bar = strchr(buf, '|');
            char *j = bar ? strdup(bar + 1) : NULL;
            if (!j) continue;
            outbox[outbox_n++] = (out_t){ .seq = (uint32_t)strtoul(buf, NULL, 10), .json = j, .slot = (uint8_t)k };
        }
        qsort(outbox, (size_t)outbox_n, sizeof(out_t), out_cmp);
        if (outbox_n) outbox_seq = outbox[outbox_n - 1].seq + 1;
    }
    atomic_store(&unsent_n, outbox_n);
}

/* After the server fails to take one, the next try waits 20 s, then twice as long each time up to
 * 5 minutes (a server in trouble isn't asked every 20 s); something new the child does tries at once.
 *
 * One event the server will never take must not hold back everything behind it (it did: oldest
 * first, for ever). So: an answer that says "never" (a 4xx that is not about this handheld's token
 * or the server being busy) drops the event. An answer that says "not now" (5xx) tries the next
 * event too: if that one is taken, the server is fine and the first one is what it chokes on, a
 * strike against it, and three strikes drop it. If the next one fails as well the server is down,
 * and everything waits. An event the server has answered OUTBOX_TRIES times without taking is
 * dropped whatever the answers were (about five hours). */
#define OUTBOX_WAIT_MS 20000
#define OUTBOX_WAIT_MAX_MS (5 * 60 * 1000)
#define OUTBOX_STRIKES 3
#define OUTBOX_TRIES 60
static uint32_t outbox_wait_ms;
static int64_t outbox_next_us;

static void outbox_flush(void)
{
    if (!CONFIG_MYTOKI_EVENTS_URL[0] || !wifi_up || !outbox_n || esp_timer_get_time() < outbox_next_us) return;
    int stuck = -1;   /* one the server answered "not now" to, while we see whether the next is taken */
    bool failed = false;
    for (int i = 0; i < outbox_n && !failed; ) {
        int st = http(CONFIG_MYTOKI_EVENTS_URL, outbox[i].json, NULL, NULL, false);
        if (st >= 200 && st < 300) {
            outbox_drop(i);
            if (stuck >= 0) {   /* the server is fine: the one before is what it can't take */
                if (++outbox[stuck].strikes >= OUTBOX_STRIKES) {
                    ESP_LOGW(TAG, "an event the server keeps refusing is dropped: %s", outbox[stuck].json);
                    outbox_drop(stuck);
                    i--;
                }
                stuck = -1;
            }
            continue;
        }
        bool never = st >= 400 && st < 500 && st != 401 && st != 403 && st != 408 && st != 429;
        if (never || (st >= 400 && ++outbox[i].tries >= OUTBOX_TRIES)) {
            ESP_LOGW(TAG, "an event the server will not take (HTTP %d) is dropped: %s", st, outbox[i].json);
            outbox_drop(i);
            continue;
        }
        if (st >= 500 && stuck < 0 && i + 1 < outbox_n) { stuck = i++; continue; }   /* is it this one, or the server? */
        failed = true;
    }
    if (failed || stuck >= 0) {
        outbox_wait_ms = !outbox_wait_ms ? OUTBOX_WAIT_MS : outbox_wait_ms * 2 > OUTBOX_WAIT_MAX_MS ? OUTBOX_WAIT_MAX_MS : outbox_wait_ms * 2;
        outbox_next_us = esp_timer_get_time() + (int64_t)outbox_wait_ms * 1000;
    } else outbox_wait_ms = 0;
}

/* ================================================================ the last day, kept */
/* The day as the server last sent it, with its ETag: sent back with the next ask, so while nothing
 * has changed the server answers 304 (one small query) and the app gets this copy again. It is kept
 * in its own flash partition ("plan") too: after a restart while the server can't be reached,
 * MyToki carries on with it (the app takes it only if it is today's) instead of waiting on
 * "Getting your day ready". */
#define PLAN_MAGIC 0x4d544b31u   /* "MTK1" */
typedef struct { uint32_t magic, len, hash; char etag[84]; } plan_head_t;
static char *day_body;            /* PSRAM */
static size_t day_len;
static uint32_t day_saved_hash;
static char day_etag[84];
static bool cache_offered;

static uint32_t fnv1a(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

static const esp_partition_t *plan_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "plan");
}

static void plan_cache_load(void)
{
    const esp_partition_t *pt = plan_partition();
    plan_head_t h;
    if (!pt || esp_partition_read(pt, 0, &h, sizeof h) != ESP_OK) return;
    if (h.magic != PLAN_MAGIC || !h.len || sizeof h + h.len > pt->size) return;
    char *b = heap_caps_malloc(h.len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b) return;
    if (esp_partition_read(pt, sizeof h, b, h.len) != ESP_OK || fnv1a(b, h.len) != h.hash) { free(b); return; }
    b[h.len] = 0;
    day_body = b;
    day_len = h.len;
    day_saved_hash = h.hash;
    h.etag[sizeof h.etag - 1] = 0;
    snprintf(day_etag, sizeof day_etag, "%s", h.etag);
    ESP_LOGI(TAG, "kept day: %u bytes", (unsigned)h.len);
}

/* Written only when the day has changed, and only by the net task (plan_cache_tick): erasing stalls
 * the screen a moment. */
static void plan_cache_save(void)
{
    const esp_partition_t *pt = plan_partition();
    if (!day_body) return;
    uint32_t hash = fnv1a(day_body, day_len);
    if (!pt || hash == day_saved_hash || sizeof(plan_head_t) + day_len > pt->size) return;
    plan_head_t h = { .magic = PLAN_MAGIC, .len = (uint32_t)day_len, .hash = hash };
    snprintf(h.etag, sizeof h.etag, "%s", day_etag);
    size_t erase = (sizeof h + day_len + pt->erase_size - 1) / pt->erase_size * pt->erase_size;
    if (esp_partition_erase_range(pt, 0, erase) != ESP_OK) return;
    /* the header last: a write cut short leaves no header, so no half a day */
    if (esp_partition_write(pt, sizeof h, day_body, day_len) == ESP_OK && esp_partition_write(pt, 0, &h, sizeof h) == ESP_OK)
        day_saved_hash = hash;
}

/* A changed day is not written the moment it arrives: that is most often seconds after the child
 * pressed Done (their Done changes the day), and the erase froze the celebration. It waits for the
 * screen to go dark (put down: nothing is being drawn), and is written within 10 minutes whatever
 * happens, for a MyToki that is never put down. A restart meanwhile loses only this copy: the day is
 * asked for again, and the copy from before (if any) still stands in until the server answers.
 * Called by the net task each time round (every 5 s at most, and at once when the screen goes dark). */
#define PLAN_SAVE_MAX_US (10 * 60 * 1000000LL)
static int64_t plan_save_since_us;   /* when the day first differed from the kept copy; 0: nothing waits */

static void plan_cache_later(void)
{
    if (!plan_save_since_us) plan_save_since_us = esp_timer_get_time() | 1;   /* (never 0) */
}

static void plan_cache_tick(void)
{
    if (!plan_save_since_us) return;
    if (!screen_dark && esp_timer_get_time() - plan_save_since_us < PLAN_SAVE_MAX_US) return;
    plan_save_since_us = 0;   /* whether or not it worked: the next changed day tries again */
    plan_cache_save();
}

/* The kept day to the app, once, while it has none and the clock can tell whether it's today's. */
static void plan_cache_offer(void)
{
    if (cache_offered || !day_body || !clock_good) return;
    cache_offered = true;
    if (bsp_display_lock(-1) == ESP_OK) {
        mytoki_day_cached(day_body, day_len);
        bsp_display_unlock();
    }
}

/* How often the quick look (below) asks, balanced against the battery and the server: the radio is
 * what drains the one, and every look is a query on the other. The screen on: every 10 s in a hand,
 * every 5 s on the charger (power doesn't matter there). Dark: every 2 minutes, every 10 at night
 * while the child sleeps, on the charger too. It used to be every 5 s on the charger whatever the
 * screen did, so a MyToki charging by the bed asked all night, about 10,000 times a day each, with
 * nobody looking: more than the database can take from many of them. Picked up, it looks at once
 * (hal_screen). Off the charger on a low battery: once a minute at most. */
static volatile bool night;
void hal_set_night(bool is_night) { night = is_night; }

static uint32_t look_every_ms(void)
{
    bool plugged = bat_plugged;
    uint32_t ms = !screen_dark ? (plugged ? 5000 : 10000) : night ? 10 * 60000 : 2 * 60000;
    return !plugged && bat_percent <= 15 && ms < 60000 ? 60000 : ms;
}

/* The app asks for the day every 30 s. While the quick look has just found nothing new, the kept day
 * answers without the radio; a real ask still goes at least every 5 minutes (a new build of the
 * plan code changes the day without changing its number). */
#define DAY_ASK_MAX_US (5 * 60 * 1000000LL)
#define DAY_ASK_MAX_DARK_US (30 * 60 * 1000000LL)   /* dark: the quick look still sees a change at once */
static int64_t look_same_us, day_asked_us;

static void fetch_day(bool changed)
{
    if (!CONFIG_MYTOKI_DAY_URL[0]) {
        /* no server yet: the built-in demo day */
        with_lock_day(demo_day_start, (size_t)(demo_day_end - demo_day_start));
        return;
    }
    if (!CONFIG_MYTOKI_DEVICE_TOKEN[0]) { with_lock_fail(3); return; } /* not paired: the device shows its code */
    int64_t now = esp_timer_get_time();
    if (!changed && day_body && day_etag[0] && look_same_us && now - look_same_us < (look_every_ms() + 2000) * 1000LL &&
        now - day_asked_us < (screen_dark ? DAY_ASK_MAX_DARK_US : DAY_ASK_MAX_US)) {
        with_lock_day(day_body, day_len);
        return;
    }
    plan_cache_offer();
    /* asked just after start-up: give Wi-Fi a moment to join before saying "Let's reconnect" */
    for (int i = 0; i < 100 && !wifi_up && CONFIG_MYTOKI_WIFI_SSID[0]; i++) vTaskDelay(pdMS_TO_TICKS(100));
    if (!wifi_up) { plan_cache_offer(); with_lock_fail(0); return; }
    outbox_flush();   /* what the child did goes first, so the day that comes back has it */
    body_t b = { 0 };
    got_etag[0] = 0;
    day_asked_us = esp_timer_get_time();
    int st = http(CONFIG_MYTOKI_DAY_URL, NULL, day_body && day_etag[0] ? day_etag : NULL, &b, false);
    if (st == 304 && day_body) with_lock_day(day_body, day_len);   /* nothing changed */
    else if (st == 200 && b.buf) {
        char *keep = heap_caps_malloc(b.len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (keep) {
            memcpy(keep, b.buf, b.len + 1);
            free(day_body);
            day_body = keep;
            day_len = b.len;
            snprintf(day_etag, sizeof day_etag, "%s", got_etag);
        }
        with_lock_day(b.buf, b.len);
        if (keep) plan_cache_later();
    } else {
        ESP_LOGW(TAG, "day plan: HTTP %d", st);
        plan_cache_offer();   /* the server's answer may have set the clock */
        with_lock_fail(st < 0 ? 0 : 1);
    }
    free(b.buf);
}

/* ================================================================ the quick look */
/* While there's a day: has it changed? One small call to the database
 * (rest/v1/rpc/mytoki_plan_version, on the day plan's host) with this handheld's token returns its
 * child's change number; the whole day is fetched only when that has moved past the kept day's
 * ETag ("<build>-<date>-<child>-<number>"), or the date has. A grown-up's test ring or new time so
 * shows within seconds, for one index lookup a look and no function call. Paced by look_every_ms;
 * after a failure it waits twice as long each time, from 5 s up to 5 minutes. */
#define LOOK_MS 5000
#define LOOK_MAX_MS (5 * 60 * 1000)
static char look_url[160];
static uint32_t look_wait_ms = LOOK_MS;

static void look_init(void)
{
    const char *f = strstr(CONFIG_MYTOKI_DAY_URL, "/functions/v1/");
    if (!f || !CONFIG_MYTOKI_ANON_KEY[0] || !CONFIG_MYTOKI_DEVICE_TOKEN[0]) return;
    snprintf(look_url, sizeof look_url, "%.*s/rest/v1/rpc/mytoki_plan_version", (int)(f - CONFIG_MYTOKI_DAY_URL), CONFIG_MYTOKI_DAY_URL);
}

/* The kept day's ETag: its date and change number. */
static bool etag_parts(char date[11], long long *number)
{
    const char *q = strchr(day_etag, '"');
    const char *dash = q ? strchr(q + 1, '-') : NULL;
    const char *last = q ? strrchr(q + 1, '-') : NULL;
    if (!dash || !last || last == dash) return false;
    snprintf(date, 11, "%.10s", dash + 1);
    *number = strtoll(last + 1, NULL, 10);
    return true;
}

static void quick_look(void)
{
    if (!look_url[0] || !wifi_up || !day_body || !day_etag[0] || esp_timer_get_time() < look_next_us) return;
    char date[11], today[11], post[160];
    long long have = 0;
    if (!etag_parts(date, &have)) return;
    snprintf(post, sizeof post, "{\"p_token\":\"%s\"}", CONFIG_MYTOKI_DEVICE_TOKEN);
    body_t b = { 0 };
    int st = http(look_url, post, NULL, &b, true);
    bool ok = st == 200 && b.buf && b.buf[0] >= '0' && b.buf[0] <= '9';   /* "null": this token is unknown */
    long long now_number = ok ? strtoll(b.buf, NULL, 10) : 0;
    free(b.buf);
    look_wait_ms = ok ? LOOK_MS : look_wait_ms * 2 > LOOK_MAX_MS ? LOOK_MAX_MS : look_wait_ms * 2;
    look_next_us = esp_timer_get_time() + (int64_t)(ok ? look_every_ms() : look_wait_ms) * 1000;
    if (!ok) { look_same_us = 0; return; }
    snprintf(today, sizeof today, "%s", date);
    if (clock_good) {
        time_t t = time(NULL);
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(today, sizeof today, "%Y-%m-%d", &tm);
    }
    if (now_number != have || strcmp(today, date)) { look_same_us = 0; fetch_day(true); }
    else look_same_us = esp_timer_get_time();
}

static void net_task(void *arg)
{
    (void)arg;
    net_msg_t m;
    for (;;) {
        power_poll();
        if (xQueueReceive(net_q, &m, pdMS_TO_TICKS(LOOK_MS)) == pdTRUE) {
            if (m.kind == 0) fetch_day(false);
            else if (m.kind == 1 && m.json) {
                outbox_add(m.json);
                outbox_next_us = 0;
            }
        }
        plan_cache_tick();
        outbox_flush();
        quick_look();
        plan_cache_tick();   /* the look may have brought a new day, with the screen dark already */
    }
}

/* Out of reach of its Wi-Fi (school, the car, a weekend away): it used to ask again the moment each
 * try failed, so the radio searched without a pause and the chip never slept, for as long as it was
 * away (audit, 2026-12-17). Now the first try is at once (a blip), then it waits 5 s, 10 s, 20 s ...
 * up to 5 minutes between tries. Picked up (the screen comes on), it tries at once. */
#define WIFI_RETRY_MS 5000
#define WIFI_RETRY_MAX_MS (5 * 60 * 1000)
static esp_timer_handle_t wifi_retry;
static volatile uint32_t wifi_wait_ms;   /* the wait before the next try; 0: straight away */
static volatile bool wifi_trying;        /* a try is under way, or it has joined: until it drops */

static void wifi_later(uint32_t ms)
{
    if (!wifi_retry) return;
    esp_timer_stop(wifi_retry);
    esp_timer_start_once(wifi_retry, (uint64_t)ms * 1000);
}

static void wifi_try(void)
{
    if (wifi_trying) return;
    wifi_trying = true;
    if (esp_wifi_connect() == ESP_OK) return;
    wifi_trying = false;   /* it would not even start: again in half a minute, rather than never */
    wifi_later(30000);
}

static void wifi_retry_cb(void *arg)
{
    (void)arg;
    if (!wifi_up) wifi_try();
}

static void wifi_hurry(void)
{
    if (!wifi_started || wifi_up || wifi_trying) return;   /* joined, or trying already */
    if (wifi_retry) esp_timer_stop(wifi_retry);
    wifi_wait_ms = WIFI_RETRY_MS;
    wifi_try();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) wifi_try();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_up = false;
        wifi_trying = false;
        uint32_t wait = wifi_wait_ms;
        wifi_wait_ms = !wait ? WIFI_RETRY_MS : wait * 2 > WIFI_RETRY_MAX_MS ? WIFI_RETRY_MAX_MS : wait * 2;
        if (!wait || !wifi_retry) wifi_try();
        else wifi_later(wait);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        wifi_up = true;
        wifi_wait_ms = 0;
        if (wifi_retry) esp_timer_stop(wifi_retry);
        ESP_LOGI(TAG, "online");
        hal_request_day();
    }
}

static void on_sntp(struct timeval *tv)
{
    (void)tv;
    if (!CONFIG_MYTOKI_DEMO_TIME[0]) clock_good = true;
}

static void wifi_start(void)
{
    if (!CONFIG_MYTOKI_WIFI_SSID[0]) { ESP_LOGW(TAG, "no Wi-Fi set (menuconfig > MyToki): offline"); return; }
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    const esp_timer_create_args_t retry = { .callback = wifi_retry_cb, .name = "wifi-retry" };
    if (esp_timer_create(&retry, &wifi_retry) != ESP_OK) wifi_retry = NULL;   /* without it: straight back, as before */
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    wifi_config_t wc = { 0 };
    strncpy((char *)wc.sta.ssid, CONFIG_MYTOKI_WIFI_SSID, sizeof wc.sta.ssid - 1);
    strncpy((char *)wc.sta.password, CONFIG_MYTOKI_WIFI_PASSWORD, sizeof wc.sta.password - 1);
    wc.sta.listen_interval = 10;   /* dark (WIFI_PS_MAX_MODEM): it wakes for every tenth beacon, about a second */
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    esp_wifi_start();
    esp_wifi_set_ps(screen_dark ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);   /* the radio sleeps between the access point's beacons */
    wifi_started = true;
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.sync_cb = on_sntp;
    esp_netif_sntp_init(&sntp);
}

/* ================================================================ the two buttons */
/* The button at 1 o'clock (a pin: BOOT) and the check button at 11 o'clock: a second pin, or the
 * board's PWR key, which only the power chip sees. With a check button the one at 1 o'clock is Home;
 * without, it is the only button and does both jobs. */
#ifdef CONFIG_MYTOKI_CHECK_PWR_KEY
#define AXP_IRQ_EN2 0x41      /* bit 1: the PWR key going down, bit 3: a short press */
#define AXP_IRQ_STATUS2 0x49  /* the same bits; writing a 1 clears it */
#define AXP_PKEY_DOWN 0x02
/* True once for each press of the PWR key (the chip latches it until it is cleared here). */
static bool pwr_key_pressed(void)
{
    static bool armed;
    if (!axp) return false;   /* the power chip is found by the battery's first look */
    if (!armed) {
        uint8_t en = 0;
        if (!axp_read(AXP_IRQ_EN2, &en)) return false;
        uint8_t on[2] = { AXP_IRQ_EN2, (uint8_t)(en | AXP_PKEY_DOWN) }, clr[2] = { AXP_IRQ_STATUS2, 0xFF };
        i2c_master_transmit(axp, on, 2, 50);
        i2c_master_transmit(axp, clr, 2, 50);
        armed = true;
        return false;
    }
    uint8_t st = 0;
    if (!axp_read(AXP_IRQ_STATUS2, &st) || !(st & AXP_PKEY_DOWN)) return false;
    uint8_t clr[2] = { AXP_IRQ_STATUS2, st };
    i2c_master_transmit(axp, clr, 2, 50);
    return true;
}
#endif

static void button_task(void *arg)
{
    (void)arg;
    const int pins[2] = { CONFIG_MYTOKI_BUTTON_GPIO, CONFIG_MYTOKI_CHECK_GPIO };
#ifdef CONFIG_MYTOKI_CHECK_PWR_KEY
    const bool two = true;
#else
    const bool two = CONFIG_MYTOKI_CHECK_GPIO >= 0;
#endif
    const int KIND[2] = { two ? 2 : 3, 0 };   /* 1 o'clock: Home (alone: both jobs); 11 o'clock: check */
    for (int k = 0; k < 2; k++) {
        if (pins[k] < 0) continue;
        gpio_config_t io = { .pin_bit_mask = 1ULL << pins[k], .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
        gpio_config(&io);
    }
    int last[2] = { 1, 1 }, stable[2] = { 0, 0 };
    bool down[2] = { false, false };
#ifdef CONFIG_MYTOKI_CHECK_PWR_KEY
    int look = 0;
#endif
    for (;;) {
        for (int k = 0; k < 2; k++) {
            if (pins[k] < 0) continue;
            int v = gpio_get_level((gpio_num_t)pins[k]);
            if (v != last[k]) { stable[k] = 0; last[k] = v; }
            else if (++stable[k] == (screen_dark ? 1 : 3)) {
                if (v == 0) { /* pressed for 30 ms (dark: two looks, 50 ms apart) */
                    input_t in = { .kind = KIND[k] };
                    xQueueSend(input_q, &in, 0);
                    down[k] = true;
                } else if (down[k]) { /* and let go again: a task is finished by holding the button */
                    input_t in = { .kind = 4 };
                    xQueueSend(input_q, &in, 0);
                    down[k] = false;
                }
            }
        }
#ifdef CONFIG_MYTOKI_CHECK_PWR_KEY
        /* the power chip is asked every 50 ms (200 ms while dark): a talk on the I2C bus each time */
        if (++look >= (screen_dark ? 4 : 5)) {
            look = 0;
            if (pwr_key_pressed()) { input_t in = { .kind = 0 }; xQueueSend(input_q, &in, 0); }
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(screen_dark ? 50 : 10));
    }
}

/* ================================================================ motion */
#ifdef CONFIG_MYTOKI_IMU

/* QMI8658 (QST), the dev board's 6-axis IMU; only the accelerometer is read. Register codes
 * from the datasheet; check them against the BSP's own qmi8658 component once ESP-IDF is here. */
#define QMI_ADDR 0x6B           /* 0x6A when SA0 is pulled low */
#define QMI_WHO_AM_I 0x00       /* reads 0x05 */
#define QMI_CTRL1 0x02          /* 0x40: address auto-increment */
#define QMI_CTRL2 0x03          /* 0x16: accel +-4 g (full scale bits 6:4 = 001), 125 Hz (ODR 0110); 0x23 was +-8 g, halving every reading */
#define QMI_CTRL7 0x08          /* 0x01: accel on */
#define QMI_AX_L 0x35
/* Which sensor axis is the screen's x (right), y (12 o'clock), z (out of the screen), and its
 * sign. Tilted on the board (2026-10-20): the chip sits a quarter turn from the screen, so the
 * right edge down raises the sensor's y and the bottom edge down raises its x; screen up reads +z. */
#define IMU_AX 1
#define IMU_AY 0
#define IMU_AZ 2
#define IMU_SX -1
#define IMU_SY 1
#define IMU_SZ 1

static i2c_master_dev_handle_t imu;

static bool imu_write(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_master_transmit(imu, b, 2, 50) == ESP_OK;
}

static bool imu_read(uint8_t reg, uint8_t *buf, size_t n)
{
    return i2c_master_transmit_receive(imu, &reg, 1, buf, n, 50) == ESP_OK;
}

static void motion_task(void *arg)
{
    (void)arg;
    i2c_master_bus_handle_t bus = NULL;
    if (bsp_i2c_init() != ESP_OK || (bus = bsp_i2c_get_handle()) == NULL) { ESP_LOGW(TAG, "no I2C bus: no motion"); vTaskDelete(NULL); return; }
    i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = QMI_ADDR, .scl_speed_hz = 400000 };
    if (i2c_master_bus_add_device(bus, &cfg, &imu) != ESP_OK) { ESP_LOGW(TAG, "no IMU device: no motion"); vTaskDelete(NULL); return; }
    uint8_t who = 0;
    if (!imu_read(QMI_WHO_AM_I, &who, 1) || who != 0x05) { ESP_LOGW(TAG, "QMI8658 not found (who am I 0x%02x): no motion", who); vTaskDelete(NULL); return; }
    imu_write(QMI_CTRL1, 0x40);
    imu_write(QMI_CTRL2, 0x16);
    imu_write(QMI_CTRL7, 0x01);
    ESP_LOGI(TAG, "motion: QMI8658 at 100 Hz");
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(screen_dark ? 80 : 10));   /* dark: 12.5 Hz still sees a pickup (it takes 150 ms) */
        uint8_t raw[6];
        if (!imu_read(QMI_AX_L, raw, 6)) continue;
        float a[3];
        for (int i = 0; i < 3; i++) a[i] = (int16_t)(raw[i * 2] | (raw[i * 2 + 1] << 8)) * (4.0f / 32768.0f);
        input_t in = { 1, IMU_SX * a[IMU_AX], IMU_SY * a[IMU_AY], IMU_SZ * a[IMU_AZ] };
        xQueueSend(input_q, &in, 0); /* full: a dropped sample costs nothing */
    }
}
#endif

/* ================================================================ chimes */
typedef struct { float f; int at, dur; float gain; } note_t;
static const note_t SOUNDS[][4] = {
    [HAL_SOUND_START] = { { 659, 0, 180, .5f }, { 880, 120, 250, .5f } },
    [HAL_SOUND_DONE] = { { 784, 0, 140, .5f }, { 988, 100, 140, .5f }, { 1319, 200, 350, .5f } },
    [HAL_SOUND_TICK] = { { 1175, 0, 90, .35f } },
    [HAL_SOUND_SOON] = { { 880, 0, 300, .5f }, { 659, 280, 400, .5f } },
    [HAL_SOUND_CHIME] = { { 784, 0, 350, .5f }, { 1047, 220, 600, .5f } }, /* the MyToki chime: G5 then C6 */
    [HAL_SOUND_BEDTIME] = { { 523, 0, 500, .35f }, { 392, 400, 800, .35f } },
    /* the morning alarm: a music-box phrase that loops every 2 s while it rings, soft, then a little
     * louder, then as loud as it gets (still softer than the chimes) */
    [HAL_SOUND_ALARM] = { { 523, 0, 600, .3f }, { 659, 220, 600, .3f }, { 784, 440, 600, .3f }, { 659, 660, 600, .3f } },
    [HAL_SOUND_ALARM_SOFT] = { { 523, 0, 600, .12f }, { 659, 220, 600, .12f }, { 784, 440, 600, .12f }, { 659, 660, 600, .12f } },
    [HAL_SOUND_ALARM_MID] = { { 523, 0, 600, .2f }, { 659, 220, 600, .2f }, { 784, 440, 600, .2f }, { 659, 660, 600, .2f } },
    /* the games: short and quiet */
    [HAL_SOUND_POP] = { { 1568, 0, 60, .16f }, { 2093, 30, 70, .12f } },
    [HAL_SOUND_EAT] = { { 988, 0, 60, .16f }, { 1319, 50, 90, .14f } },
    [HAL_SOUND_BOUNCE] = { { 440, 0, 70, .2f } },
    [HAL_SOUND_FLIP] = { { 1760, 0, 40, .1f } },
    [HAL_SOUND_MISS] = { { 523, 0, 120, .18f }, { 392, 100, 180, .18f } },
    [HAL_SOUND_WIN] = { { 659, 0, 120, .22f }, { 784, 100, 120, .22f }, { 1047, 200, 300, .22f } },
    [HAL_SOUND_LOSE] = { { 659, 0, 160, .2f }, { 523, 140, 160, .2f }, { 392, 280, 320, .2f } },
    [HAL_SOUND_POWER] = { { 784, 0, 90, .18f }, { 988, 70, 90, .18f }, { 1175, 140, 90, .18f }, { 1568, 210, 200, .18f } },
};

static volatile uint8_t volume_want = 34;   /* the pull-down's sound slider; the sound task applies it */
void hal_set_volume(uint8_t percent) { volume_want = percent > 100 ? 100 : percent; }

/* The morning alarm and "Ring MyToki now" are a grown-up's, not the slider's: they never play more
 * quietly than a new MyToki's level, and they play with the sound turned right down too (the slider
 * at 0 used to silence the alarm; audit, 2026-12-17). A grown-up turns the alarm itself off in the app. */
#define ALARM_FLOOR 34
static bool is_alarm(hal_sound_t s) { return s == HAL_SOUND_ALARM || s == HAL_SOUND_ALARM_SOFT || s == HAL_SOUND_ALARM_MID; }
static uint8_t volume_for(hal_sound_t s) { return is_alarm(s) && volume_want < ALARM_FLOOR ? ALARM_FLOOR : volume_want; }

void hal_play(hal_sound_t s)
{
    if (!sound_q || !volume_for(s)) return;
    /* a game's little sounds come fast: one waiting already is enough, so they never fall behind */
    if (s >= HAL_SOUND_POP && uxQueueMessagesWaiting(sound_q) > 0) return;
    xQueueSend(sound_q, &s, 0);
}

/* ================================================================ the voice */
/* MyToki's recorded voice: every sentence it knows as an MP3 clip in the "voice" partition, packed
 * by device/tools/voice_pack.py ("MTV1", a count, then rows of key, start and size sorted by key).
 * A sentence nobody recorded (a task a grown-up named since the pack was made) is not said. */
#define SOUND_VOICE ((hal_sound_t)250)   /* in the sound queue: say what voice_next holds */
typedef struct { uint32_t key, at, size; } voice_row_t;
static const esp_partition_t *voice_part;
static voice_row_t *voice_rows;
static uint32_t voice_count;
static portMUX_TYPE voice_mux = portMUX_INITIALIZER_UNLOCKED;
static struct { uint32_t at[2], size[2]; int n; } voice_next;   /* a name, then its "Next step" */
static volatile uint32_t voice_turn;   /* goes up with every sentence: the one being said stops */

static void voice_load(void)
{
    voice_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x41, "voice");
    struct { char magic[4]; uint32_t count; } head;
    if (!voice_part || esp_partition_read(voice_part, 0, &head, sizeof head) != ESP_OK
        || memcmp(head.magic, "MTV1", 4) || !head.count || head.count > 4000) {
        ESP_LOGW(TAG, "no voice clips on this MyToki: it stays quiet");
        return;
    }
    voice_rows = heap_caps_malloc(head.count * sizeof(voice_row_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!voice_rows || esp_partition_read(voice_part, sizeof head, voice_rows, head.count * sizeof(voice_row_t)) != ESP_OK) {
        free(voice_rows);
        voice_rows = NULL;
        return;
    }
    voice_count = head.count;
    ESP_LOGI(TAG, "voice: %u clips", (unsigned)voice_count);
}

/* The clip that holds these words (n bytes of text), or NULL. The words are made plain first, as
 * voice_pack.py does: lower case letters and digits, one space between words, apostrophes (straight
 * or curly) and anything that is not plain ASCII dropped. */
static const voice_row_t *voice_find(const char *text, size_t n)
{
    uint32_t h = 0x811C9DC5;
    bool gap = false, any = false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\'' || c >= 0x80) continue;
        bool word = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!word) { gap = any; continue; }
        if (gap) { h = (h ^ ' ') * 0x01000193; gap = false; }
        if (c >= 'A' && c <= 'Z') c += 32;
        h = (h ^ c) * 0x01000193;
        any = true;
    }
    if (!any) return NULL;
    int lo = 0, hi = (int)voice_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (voice_rows[mid].key == h) return &voice_rows[mid];
        if (voice_rows[mid].key < h) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

void hal_speak(const char *text)
{
    if (!text || !text[0] || !sound_q || !voice_rows || !volume_want) return;
    const voice_row_t *clip[2] = { NULL, NULL };
    int n = 0;
    size_t len = strlen(text);
    const char *step = strstr(text, " Next step: ");
    const char *comma = strrchr(text, ',');
    if ((clip[0] = voice_find(text, len)) != NULL) n = 1;
    else if (step) {
        /* "Bath. Next step: Wash hair": the name's clip, then the step's */
        if ((clip[n] = voice_find(text, (size_t)(step - text))) != NULL) n++;
        if ((clip[n] = voice_find(step, len - (size_t)(step - text))) != NULL) n++;
    } else if (comma && (clip[0] = voice_find(text, (size_t)(comma - text))) != NULL) n = 1;   /* "Good morning, Noora!": without the name */
    if (!n) { ESP_LOGI(TAG, "no clip for: %s", text); return; }
    taskENTER_CRITICAL(&voice_mux);
    for (int i = 0; i < n; i++) { voice_next.at[i] = clip[i]->at; voice_next.size[i] = clip[i]->size; }
    voice_next.n = n;
    voice_turn++;
    taskEXIT_CRITICAL(&voice_mux);
    hal_sound_t s = SOUND_VOICE;
    xQueueSend(sound_q, &s, 0);
}

/* The speaker: our own playback-only I2S channel and ES8311, as the board package sets them up but
 * without its microphone channel. Its bsp_audio_init turned both channels on at start-up for good,
 * and a running I2S channel holds a power lock that kept the chip from ever sleeping. Here the codec,
 * the amplifier and the channel are opened for a sound and closed after SPK_IDLE_MS of quiet. */
#define SPK_RATE 22050
#define SPK_IDLE_MS 2000
#define SPK_FULL 30000.0f   /* a sound's 1.0 */
static i2s_chan_handle_t spk_tx;

static esp_codec_dev_handle_t speaker_new(void)
{
    if (bsp_i2c_init() != ESP_OK) return NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(CONFIG_BSP_I2S_NUM, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    i2s_chan_handle_t tx = NULL;
    if (i2s_new_channel(&cc, &tx, NULL) != ESP_OK) return NULL;
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SPK_RATE),
        .slot_cfg = I2S_STD_PHILIP_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = { .mclk = BSP_I2S_MCLK, .bclk = BSP_I2S_SCLK, .ws = BSP_I2S_LCLK, .dout = BSP_I2S_DOUT, .din = I2S_GPIO_UNUSED },
    };
    if (i2s_channel_init_std_mode(tx, &std) != ESP_OK) { i2s_del_channel(tx); return NULL; }   /* left off: opening turns it on */
    spk_tx = tx;
    audio_codec_i2s_cfg_t ic = { .port = CONFIG_BSP_I2S_NUM, .tx_handle = tx };
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&ic);
    audio_codec_i2c_cfg_t i2c = { .port = BSP_I2C_NUM, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bsp_i2c_get_handle() };
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&i2c);
    const audio_codec_gpio_if_t *gpio = audio_codec_new_gpio();
    if (!data || !ctrl || !gpio) return NULL;
    es8311_codec_cfg_t es = {
        .ctrl_if = ctrl,
        .gpio_if = gpio,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = BSP_POWER_AMP_IO,
        .pa_reverted = false,
        .master_mode = false,
        .use_mclk = true,
        .digital_mic = false,
        .invert_mclk = false,
        .invert_sclk = false,
        .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3 },
    };
    const audio_codec_if_t *codec = es8311_codec_new(&es);
    if (!codec) return NULL;
    esp_codec_dev_cfg_t dc = { .dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec, .data_if = data };
    return esp_codec_dev_new(&dc);
}

/* Says the sentence waiting in voice_next: each clip read from flash, decoded a frame at a time and
 * brought from its own rate (24 kHz) to the speaker's. A newer sentence or the sound turned off
 * stops it. Runs in the sound task, the speaker already open. */
static void voice_say(esp_codec_dev_handle_t spk)
{
    static HMP3Decoder dec;
    static int16_t *frame, *out;
    uint32_t at[2], size[2], turn;
    taskENTER_CRITICAL(&voice_mux);
    int n = voice_next.n;
    for (int i = 0; i < n; i++) { at[i] = voice_next.at[i]; size[i] = voice_next.size[i]; }
    voice_next.n = 0;
    turn = voice_turn;
    taskEXIT_CRITICAL(&voice_mux);
    if (!n) return;   /* said already: a second tap's message, after the first took the newest words */
    if (!dec) {
        /* the decoder's own working memory (about 24 KB in pieces under 16 KB, which malloc would
         * take from internal RAM, the scarce kind the Wi-Fi and the speaker need): from PSRAM */
        heap_caps_malloc_extmem_enable(0);
        dec = MP3InitDecoder();
        heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
    }
    if (!frame) frame = heap_caps_malloc(1152 * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) out = heap_caps_malloc(1152 * 3 * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);   /* up to 3 out for 1 in (8 kHz) */
    if (!dec || !frame || !out) return;
    for (int c = 0; c < n && turn == voice_turn; c++) {
        if (!size[c] || size[c] > 400000) continue;
        uint8_t *mp3 = heap_caps_malloc(size[c], MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!mp3) return;
        if (esp_partition_read(voice_part, at[c], mp3, size[c]) != ESP_OK) { free(mp3); return; }
        unsigned char *p = mp3;
        int left = (int)size[c];
        float pos = 0;      /* where the next speaker sample falls, counted in clip samples: 0 is `prev` */
        int16_t prev = 0;   /* the frame before's last sample */
        while (left > 4 && turn == voice_turn && volume_want) {
            int skip = MP3FindSyncWord(p, left);
            if (skip < 0) break;
            p += skip;
            left -= skip;
            unsigned char *was = p;
            int err = MP3Decode(dec, &p, &left, frame, 0);
            if (err == ERR_MP3_INDATA_UNDERFLOW) break;
            if (err) {
                if (p == was) { p++; left--; }   /* not a frame after all: look further on */
                continue;                         /* (a clip's first frame may lean on one that was cut: skipped) */
            }
            MP3FrameInfo fi;
            MP3GetLastFrameInfo(dec, &fi);
            int ch = fi.nChans > 0 ? fi.nChans : 1;
            int ns = fi.outputSamps / ch;
            if (ns <= 0 || ns > 1152 || fi.samprate < 8000) continue;
            float step = (float)fi.samprate / SPK_RATE;
            int m = 0;
            while (pos < ns && m < 1152 * 3) {
                int i = (int)pos;
                float fr = pos - i;
                int a = i ? frame[(i - 1) * ch] : prev, b = frame[i * ch];
                int16_t x = (int16_t)(a + (b - a) * fr);
                out[m * 2] = x;
                out[m * 2 + 1] = x;
                m++;
                pos += step;
            }
            pos -= ns;
            prev = frame[(ns - 1) * ch];
            if (m) esp_codec_dev_write(spk, out, m * 2 * (int)sizeof(int16_t));
        }
        free(mp3);
    }
}

static void sound_task(void *arg)
{
    (void)arg;
    const int rate = SPK_RATE;
    esp_codec_dev_handle_t spk = speaker_new();
    if (!spk) { ESP_LOGW(TAG, "no speaker"); vTaskDelete(NULL); return; }
    esp_codec_dev_sample_info_t fs = { .sample_rate = rate, .channel = 2, .bits_per_sample = 16 };
    bool open = false;
    uint8_t volume_now = 0;
    const int max_ms = 1300;
    int16_t *pcm = heap_caps_malloc((size_t)rate * max_ms / 1000 * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    hal_sound_t s;
    for (;;) {
        if (xQueueReceive(sound_q, &s, open ? pdMS_TO_TICKS(SPK_IDLE_MS) : portMAX_DELAY) != pdTRUE) {
            if (open) { esp_codec_dev_close(spk); open = false; }   /* quiet: codec, amplifier and channel off */
            continue;
        }
        if (!pcm || (s >= sizeof SOUNDS / sizeof SOUNDS[0] && s != SOUND_VOICE) || !volume_for(s)) continue;
        if (!open) {
            i2s_channel_enable(spk_tx);   /* the codec layer turns it off first to set it up, and logs an error if it was never on */
            if (esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) continue;
            open = true;
            volume_now = 0;
        }
        if (volume_now != volume_for(s)) { volume_now = volume_for(s); esp_codec_dev_set_out_vol(spk, volume_now); }
        if (s == SOUND_VOICE) { voice_say(spk); continue; }
        int end_ms = 0;
        for (int k = 0; k < 4; k++) if (SOUNDS[s][k].f > 0 && SOUNDS[s][k].at + SOUNDS[s][k].dur > end_ms) end_ms = SOUNDS[s][k].at + SOUNDS[s][k].dur;
        if (end_ms > max_ms) end_ms = max_ms;
        int n = rate * end_ms / 1000;
        for (int i = 0; i < n; i++) {
            float v = 0, t = (float)i / rate;
            for (int k = 0; k < 4; k++) {
                const note_t *nt = &SOUNDS[s][k];
                if (nt->f <= 0) continue;
                float lt = t - nt->at / 1000.0f, d = nt->dur / 1000.0f;
                if (lt < 0 || lt > d) continue;
                float env = lt < 0.015f ? lt / 0.015f : expf(-5.0f * (lt - 0.015f) / d);
                v += nt->gain * env * sinf(2 * 3.14159265f * nt->f * lt);
            }
            /* the whole of the speaker (it was 9000, about a third, until 2026-12-02): how loud it
             * is heard is the sound slider's alone. Notes that overlap may add up past 1. */
            float f = v * SPK_FULL;
            int16_t x = (int16_t)(f > 32000 ? 32000 : f < -32000 ? -32000 : f);
            pcm[i * 2] = x;
            pcm[i * 2 + 1] = x;
        }
        esp_codec_dev_write(spk, pcm, n * 2 * (int)sizeof(int16_t));
    }
}

/* ================================================================ button and motion into the app */
/* Runs in LVGL's task, which already holds the lock. */
static void input_timer(lv_timer_t *t)
{
    (void)t;
    input_t in;
    while (xQueueReceive(input_q, &in, 0) == pdTRUE) {
        if (in.kind == 0) mytoki_button();
        else if (in.kind == 2) mytoki_button_home();
        else if (in.kind == 3) mytoki_button_single();
        else if (in.kind == 4) mytoki_button_up();
        else mytoki_motion(in.x, in.y, in.z);
    }
}

/* ================================================================ the test bench */
#ifdef CONFIG_MYTOKI_BENCH
#include "driver/usb_serial_jtag.h"
#include "src/core/lv_obj_class_private.h"

/* Measures the board from a computer (device/tools/bench.py), one line each way over USB:
 *   tap X Y | swipe X0 Y0 X1 Y1 MS | button | home | time HH:MM | say WORDS | play N | vol N | stat | shot
 *   store KEY [VALUE] | restart | tree DEPTH | hide PATH 1|0 | redraw N | prof N
 * "shot" answers "shot W H" and then the screen as W x H RGB565 pixels (needs CONFIG_LV_USE_SNAPSHOT).
 * "stat" answers what happened since the last one: frames drawn, their mean and longest time, the
 * longest the app's task went without running, the processor's busy share, and the memory left. */
static struct { uint32_t frames, sum_us, max_us, stall_us; int64_t start, beat; } bench;
static volatile struct { int16_t x, y; bool down; } bench_finger;
static volatile uint32_t bench_idle[2];   /* idle-hook counts, one per core */

static void bench_refr(lv_event_t *e)
{
    int64_t now = esp_timer_get_time();
    if (lv_event_get_code(e) == LV_EVENT_REFR_START) { bench.start = now; return; }
    uint32_t d = (uint32_t)(now - bench.start);
    bench.frames++;
    bench.sum_us += d;
    if (d > bench.max_us) bench.max_us = d;
}

static void bench_beat(lv_timer_t *t)
{
    (void)t;
    int64_t now = esp_timer_get_time();
    if (bench.beat && (uint32_t)(now - bench.beat) > bench.stall_us) bench.stall_us = (uint32_t)(now - bench.beat);
    bench.beat = now;
}

/* The bench's finger goes in through the touch panel's own input (everything the app hangs on that
 * input then sees it: swipes, the wake-up tap); a real finger still works while the bench's is up. */
static lv_indev_read_cb_t bench_touch_read;
static void bench_read(lv_indev_t *i, lv_indev_data_t *d)
{
    static bool mine;   /* the last finger down was the bench's: it lifts where it was, not where a real one last was */
    if (bench_touch_read) bench_touch_read(i, d);
    if (d->state == LV_INDEV_STATE_PRESSED && !bench_finger.down) { mine = false; return; }
    if (bench_finger.down) mine = true;
    if (!mine) return;
    d->point.x = bench_finger.x;
    d->point.y = bench_finger.y;
    d->state = bench_finger.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool bench_idle0(void) { bench_idle[0]++; return false; }
static bool bench_idle1(void) { bench_idle[1]++; return false; }

static void bench_say(const char *s) { usb_serial_jtag_write_bytes(s, strlen(s), pdMS_TO_TICKS(200)); }

static void bench_stat(char *out, size_t n)
{
    static uint32_t idle_was[2];
    static int64_t stat_at;
    static uint32_t idle_full;   /* idle counts a second on a core doing nothing: the most seen */
    int64_t now = esp_timer_get_time();
    float sec = stat_at ? (now - stat_at) / 1e6f : 1;
    uint32_t i0 = bench_idle[0] - idle_was[0], i1 = bench_idle[1] - idle_was[1];
    idle_was[0] += i0; idle_was[1] += i1;
    stat_at = now;
    float r0 = i0 / sec, r1 = i1 / sec;
    if (r0 > idle_full) idle_full = (uint32_t)r0;
    if (r1 > idle_full) idle_full = (uint32_t)r1;
    snprintf(out, n, "stat sec=%.1f frames=%u avg_ms=%.1f max_ms=%.1f stall_ms=%.1f busy0=%d busy1=%d int_free=%u int_min=%u int_big=%u psram_free=%u psram_big=%u\n",
             sec, (unsigned)bench.frames, bench.frames ? bench.sum_us / 1000.0f / bench.frames : 0, bench.max_us / 1000.0f, bench.stall_us / 1000.0f,
             idle_full ? (int)(100 - 100 * r0 / idle_full) : -1, idle_full ? (int)(100 - 100 * r1 / idle_full) : -1,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    bench.frames = bench.sum_us = bench.max_us = bench.stall_us = 0;
}

/* The memory left at a step of start-up, in the log. */
void hal_esp32_bench_mark(const char *step)
{
    ESP_LOGW(TAG, "bench %s: internal free %u (largest %u), psram free %u (largest %u)", step,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
}

#if LV_USE_SNAPSHOT
static lv_draw_buf_t *shot_base, *shot_top;
static SemaphoreHandle_t shot_done;

/* In LVGL's task (its stack is the one big enough to draw on): the screen and the layer the
 * overlays live on, each as a picture. */
static void shot_take(void *arg)
{
    (void)arg;
    shot_base = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
    shot_top = lv_snapshot_take(lv_layer_top(), LV_COLOR_FORMAT_ARGB8888);
    xSemaphoreGive(shot_done);
}

static void bench_shot(void)
{
    if (!shot_done) shot_done = xSemaphoreCreateBinary();
    if (bsp_display_lock(-1) != ESP_OK) return;
    lv_async_call(shot_take, NULL);
    bsp_display_unlock();
    xSemaphoreTake(shot_done, pdMS_TO_TICKS(5000));
    char head[32];
    if (!shot_base) { usb_serial_jtag_write_bytes("shot 0 0\n", 9, pdMS_TO_TICKS(200)); return; }
    int w = shot_base->header.w, h = shot_base->header.h;
    /* the overlays laid over the screen, row by row, and sent */
    snprintf(head, sizeof head, "shot %d %d\n", w, h);
    usb_serial_jtag_write_bytes(head, strlen(head), pdMS_TO_TICKS(200));
    uint16_t *row = heap_caps_malloc((size_t)w * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    for (int y = 0; row && y < h; y++) {
        const uint16_t *b = (const uint16_t *)(shot_base->data + (size_t)y * shot_base->header.stride);
        const uint8_t *t = shot_top && y < shot_top->header.h ? shot_top->data + (size_t)y * shot_top->header.stride : NULL;
        for (int x = 0; x < w; x++) {
            uint16_t v = b[x];
            if (t && x < shot_top->header.w && t[x * 4 + 3]) {
                int a = t[x * 4 + 3];
                int r = ((v >> 11) << 3), g = ((v >> 5) & 63) << 2, bl = (v & 31) << 3;
                r = (t[x * 4 + 2] * a + r * (255 - a)) / 255;
                g = (t[x * 4 + 1] * a + g * (255 - a)) / 255;
                bl = (t[x * 4] * a + bl * (255 - a)) / 255;
                v = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (bl >> 3));
            }
            row[x] = v;
        }
        const char *p = (const char *)row;
        for (int left = w * 2; left > 0;) {
            int sent = usb_serial_jtag_write_bytes(p, (size_t)(left > 512 ? 512 : left), pdMS_TO_TICKS(1000));   /* no more than the driver's buffer holds */
            if (sent <= 0) break;
            p += sent;
            left -= sent;
        }
    }
    free(row);
    if (bsp_display_lock(-1) == ESP_OK) {
        lv_draw_buf_destroy(shot_base);
        if (shot_top) lv_draw_buf_destroy(shot_top);
        shot_base = shot_top = NULL;
        bsp_display_unlock();
    }
}
#endif

/* What is on the screen and what each part costs to draw: "tree DEPTH" lists the objects (a path
 * of child numbers from the screen "s" or the overlays' layer "t", class, place, size, hidden),
 * "hide PATH 1|0" hides one, "redraw N" draws the whole screen N times and says how long one took. */
static lv_obj_t *bench_at(const char *path)
{
    lv_obj_t *o = path[0] == 't' ? lv_layer_top() : lv_screen_active();
    for (const char *c = path + 1; *c == '.';) {
        int i = (int)strtol(c + 1, (char **)&c, 10);
        if (i < 0 || i >= (int)lv_obj_get_child_count(o)) return NULL;
        o = lv_obj_get_child(o, i);
    }
    return o;
}

static void bench_tree(lv_obj_t *o, const char *path, int depth)
{
    char out[160];
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    snprintf(out, sizeof out, "%s %s %d,%d %dx%d%s kids=%u\n", path, lv_obj_get_class(o)->name ? lv_obj_get_class(o)->name : "?",
             (int)a.x1, (int)a.y1, (int)lv_area_get_width(&a), (int)lv_area_get_height(&a),
             lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) ? " hidden" : "", (unsigned)lv_obj_get_child_count(o));
    bench_say(out);
    if (depth <= 0 || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        char sub[48];
        snprintf(sub, sizeof sub, "%s.%u", path, (unsigned)i);
        bench_tree(lv_obj_get_child(o, i), sub, depth - 1);
    }
}

static struct { int n; uint32_t us; SemaphoreHandle_t done; char without[120]; } bench_rd;

/* The objects named after the count ("redraw 20 s.0.1.0 s.0.1.15") hidden for the redraws only, or
 * shown again: the app shows and hides its own parts every quarter second, so a "hide" on its own
 * does not last. */
static void bench_without(bool hide)
{
    char paths[sizeof bench_rd.without];
    snprintf(paths, sizeof paths, "%s", bench_rd.without);
    for (char *t = strtok(paths, " "); t; t = strtok(NULL, " ")) {
        lv_obj_t *o = bench_at(t);
        if (!o) continue;
        if (hide) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void bench_redraw(void *arg)
{
    (void)arg;
    lv_display_t *d = lv_display_get_default();
    bench_without(true);
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < bench_rd.n; i++) {
        lv_obj_invalidate(lv_display_get_screen_active(d));
        lv_obj_invalidate(lv_display_get_layer_top(d));
        lv_refr_now(d);
    }
    bench_rd.us = (uint32_t)(esp_timer_get_time() - t0);
    bench_without(false);
    xSemaphoreGive(bench_rd.done);
}

#if LV_USE_PROFILER && LV_USE_PROFILER_BUILTIN
#include "src/misc/lv_profiler_builtin_private.h"
/* "prof N": LVGL's own profiler over N whole-screen redraws, added up here on the board: for each
 * of its functions the time spent in it alone (its callees taken out), in it altogether, and how
 * often it ran, per frame, the dearest first. */
#define PROF_NAMES 120
#define PROF_DEPTH 24
#define PROF_THREADS 6
static struct { char name[40]; uint64_t self, incl; uint32_t calls; } prof_fn[PROF_NAMES];
static int prof_nfn;
static struct { int fn[PROF_DEPTH]; uint64_t start[PROF_DEPTH], kids[PROF_DEPTH]; int depth; } prof_stack[PROF_THREADS];
static TaskHandle_t prof_task[PROF_THREADS];

static uint64_t prof_tick(void) { return (uint64_t)esp_timer_get_time(); }
static int prof_cpu(void) { return xPortGetCoreID(); }
static int prof_tid(void)
{
    TaskHandle_t me = xTaskGetCurrentTaskHandle();
    for (int i = 0; i < PROF_THREADS; i++) {
        if (prof_task[i] == me) return i;
        if (!prof_task[i]) { prof_task[i] = me; return i; }
    }
    return PROF_THREADS - 1;
}

/* One line of the trace: "   LVGL-<tid> [<cpu>] <sec>.<nsec>: tracing_mark_write: B|1|<function>". */
static void prof_line(const char *buf)
{
    int tid = 0, cpu = 0;
    unsigned long long sec = 0, nsec = 0;
    char tag = 0, name[40];
    if (sscanf(buf, " LVGL-%d [%d] %llu.%llu: tracing_mark_write: %c|1|%39s", &tid, &cpu, &sec, &nsec, &tag, name) != 6) return;
    if (tid < 0 || tid >= PROF_THREADS) return;
    uint64_t t = sec * 1000000ULL + nsec / 1000;
    int f = 0;
    while (f < prof_nfn && strcmp(prof_fn[f].name, name)) f++;
    if (f == prof_nfn) {
        if (prof_nfn == PROF_NAMES) return;
        snprintf(prof_fn[prof_nfn++].name, sizeof prof_fn[0].name, "%s", name);
    }
    typeof(prof_stack[0]) *st = &prof_stack[tid];
    if (tag == 'B') {
        if (st->depth < PROF_DEPTH) { st->fn[st->depth] = f; st->start[st->depth] = t; st->kids[st->depth] = 0; }
        st->depth++;
    } else if (st->depth > 0) {
        st->depth--;
        if (st->depth < PROF_DEPTH && st->fn[st->depth] == f) {
            uint64_t d = t - st->start[st->depth];
            prof_fn[f].incl += d;
            prof_fn[f].self += d > st->kids[st->depth] ? d - st->kids[st->depth] : 0;
            prof_fn[f].calls++;
            if (st->depth > 0 && st->depth - 1 < PROF_DEPTH) st->kids[st->depth - 1] += d;
        }
    }
}

static void bench_prof(void *arg)
{
    (void)arg;
    static bool ready;
    if (!ready) {
        lv_profiler_builtin_config_t cfg;
        lv_profiler_builtin_config_init(&cfg);
        cfg.buf_size = 1024 * 1024;
        cfg.tick_per_sec = 1000000;
        cfg.tick_get_cb = prof_tick;
        cfg.flush_cb = prof_line;
        cfg.tid_get_cb = prof_tid;
        cfg.cpu_get_cb = prof_cpu;
        lv_profiler_builtin_init(&cfg);
        ready = true;
    }
    memset(prof_fn, 0, sizeof prof_fn);
    memset(prof_stack, 0, sizeof prof_stack);
    prof_nfn = 0;
    lv_display_t *d = lv_display_get_default();
    bench_without(true);
    lv_profiler_builtin_set_enable(true);
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < bench_rd.n; i++) {
        lv_obj_invalidate(lv_display_get_screen_active(d));
        lv_obj_invalidate(lv_display_get_layer_top(d));
        lv_refr_now(d);
    }
    bench_rd.us = (uint32_t)(esp_timer_get_time() - t0);
    lv_profiler_builtin_set_enable(false);
    bench_without(false);
    lv_profiler_builtin_flush();
    xSemaphoreGive(bench_rd.done);
}
#endif

static void bench_do(char *line)
{
    int a, b, c, d, ms;
    char out[320];
    if (sscanf(line, "tap %d %d", &a, &b) == 2) {
        bench_finger.x = (int16_t)a; bench_finger.y = (int16_t)b; bench_finger.down = true;
        vTaskDelay(pdMS_TO_TICKS(90));
        bench_finger.down = false;
    } else if (sscanf(line, "swipe %d %d %d %d %d", &a, &b, &c, &d, &ms) == 5) {
        int steps = ms / 10 > 2 ? ms / 10 : 2;
        for (int k = 0; k <= steps; k++) {
            bench_finger.x = (int16_t)(a + (c - a) * k / steps);
            bench_finger.y = (int16_t)(b + (d - b) * k / steps);
            bench_finger.down = true;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        bench_finger.down = false;
    } else if (!strncmp(line, "button", 6) || !strncmp(line, "home", 4)) {
        input_t in = { line[0] == 'b' ? 0 : 2, 0, 0, 0 };
        xQueueSend(input_q, &in, 0);
    } else if (sscanf(line, "time %d:%d", &a, &b) == 2) {
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        tm.tm_hour = a; tm.tm_min = b; tm.tm_sec = 0;
        struct timeval tv = { .tv_sec = mktime(&tm) };
        settimeofday(&tv, NULL);
    } else if (sscanf(line, "tree %d", &a) == 1) {
        if (bsp_display_lock(-1) != ESP_OK) return;
        bench_tree(lv_screen_active(), "s", a);
        bench_tree(lv_layer_top(), "t", a);
        bsp_display_unlock();
    } else if (!strncmp(line, "hide ", 5)) {
        char *v = strchr(line + 5, ' ');
        if (v) *v++ = 0;
        if (bsp_display_lock(-1) != ESP_OK) return;
        lv_obj_t *o = bench_at(line + 5);
        if (o) { if (!v || atoi(v)) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); }
        bsp_display_unlock();
        if (!o) { bench_say("what?\n"); return; }
#if LV_USE_PROFILER && LV_USE_PROFILER_BUILTIN
    } else if (sscanf(line, "prof %d", &a) == 1 && a > 0) {
        if (!bench_rd.done) bench_rd.done = xSemaphoreCreateBinary();
        bench_rd.n = a;
        { const char *w = strchr(line + 5, ' '); snprintf(bench_rd.without, sizeof bench_rd.without, "%s", w ? w + 1 : ""); }
        if (bsp_display_lock(-1) != ESP_OK) return;
        lv_async_call(bench_prof, NULL);
        bsp_display_unlock();
        xSemaphoreTake(bench_rd.done, pdMS_TO_TICKS(60000));
        snprintf(out, sizeof out, "prof frame_ms=%.1f (slowed by the profiler)\n", bench_rd.us / 1000.0f / a);
        bench_say(out);
        for (int k = 0; k < 28; k++) {
            int best = -1;
            for (int f = 0; f < prof_nfn; f++) if (prof_fn[f].calls && (best < 0 || prof_fn[f].self > prof_fn[best].self)) best = f;
            if (best < 0) break;
            snprintf(out, sizeof out, "prof %-36s self_ms=%6.2f in_ms=%6.2f calls=%u\n", prof_fn[best].name,
                     prof_fn[best].self / 1000.0f / a, prof_fn[best].incl / 1000.0f / a, (unsigned)(prof_fn[best].calls / a));
            bench_say(out);
            prof_fn[best].calls = 0;
        }
#endif
    } else if (sscanf(line, "redraw %d", &a) == 1 && a > 0) {
        if (!bench_rd.done) bench_rd.done = xSemaphoreCreateBinary();
        bench_rd.n = a;
        { const char *w = strchr(line + 7, ' '); snprintf(bench_rd.without, sizeof bench_rd.without, "%s", w ? w + 1 : ""); }
        if (bsp_display_lock(-1) != ESP_OK) return;
        lv_async_call(bench_redraw, NULL);
        bsp_display_unlock();
        xSemaphoreTake(bench_rd.done, pdMS_TO_TICKS(30000));
        snprintf(out, sizeof out, "redraw ms=%.1f\n", bench_rd.us / 1000.0f / a);
        bench_say(out);
        return;
    } else if (!strncmp(line, "store ", 6)) {
        /* store KEY [VALUE]: a kept value set (or emptied), as the app keeps them */
        char *v = strchr(line + 6, ' ');
        if (v) *v++ = 0;
        hal_store_set(line + 6, v ? v : "");
    } else if (!strncmp(line, "restart", 7)) {
        bench_say("ok\n");
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    } else if (!strncmp(line, "say ", 4)) hal_speak(line + 4);
    else if (sscanf(line, "play %d", &a) == 1) hal_play((hal_sound_t)a);
    else if (sscanf(line, "vol %d", &a) == 1) hal_set_volume((uint8_t)a);
#if LV_USE_SNAPSHOT
    else if (!strncmp(line, "shot", 4)) { bench_shot(); return; }
#endif
    else if (!strncmp(line, "stat", 4)) {
        bench_stat(out, sizeof out);
        bench_say(out);
        return;
    } else { bench_say("what?\n"); return; }
    bench_say("ok\n");
}

static bool bench_talks;   /* a computer drives it: no log lines of its own */

static void bench_task(void *arg)
{
    (void)arg;
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.tx_buffer_size = 2048;   /* a picture of the screen is 434 KB */
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err != ESP_OK) ESP_LOGW(TAG, "bench: no USB driver (%s)", esp_err_to_name(err));
    char line[96];
    size_t n = 0;
    for (;;) {
        char ch;
        if (usb_serial_jtag_read_bytes(&ch, 1, portMAX_DELAY) != 1) continue;
        if (ch == '\r') continue;
        if (ch != '\n') { if (n < sizeof line - 1) line[n++] = ch; continue; }
        line[n] = 0;
        n = 0;
        bench_talks = true;
        if (line[0]) bench_do(line);
    }
}

/* Nobody driving it: the numbers into the log every 3 s. */
static void bench_log(lv_timer_t *t)
{
    (void)t;
    if (bench_talks) return;
    char out[320];
    bench_stat(out, sizeof out);
    ESP_LOGW(TAG, "bench %s", out);
}

static void bench_start(void)
{
    if (bsp_display_lock(-1) == ESP_OK) {
        lv_display_t *d = lv_display_get_default();
        lv_display_add_event_cb(d, bench_refr, LV_EVENT_REFR_START, NULL);
        lv_display_add_event_cb(d, bench_refr, LV_EVENT_REFR_READY, NULL);
        lv_timer_create(bench_beat, 5, NULL);
        lv_timer_create(bench_log, 3000, NULL);
        for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i)) {
            if (lv_indev_get_type(i) != LV_INDEV_TYPE_POINTER) continue;
            bench_touch_read = lv_indev_get_read_cb(i);
            lv_indev_set_read_cb(i, bench_read);
            break;
        }
        bsp_display_unlock();
    }
#if CONFIG_PM_ENABLE
    /* at full speed and never asleep: an idle count then means the same whenever it is taken (the
     * frames are drawn at full speed anyway, main.c) */
    static esp_pm_lock_handle_t fast, awake;
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "bench", &fast) == ESP_OK) esp_pm_lock_acquire(fast);
    if (esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "bench", &awake) == ESP_OK) esp_pm_lock_acquire(awake);
#endif
    esp_register_freertos_idle_hook_for_cpu(bench_idle0, 0);
    esp_register_freertos_idle_hook_for_cpu(bench_idle1, 1);
    if (xTaskCreate(bench_task, "mytoki-bench", 6144, NULL, 6, NULL) != pdPASS) ESP_LOGW(TAG, "bench: no memory for its task");
}
#endif

/* ================================================================ start-up */
void hal_esp32_init(void)
{
    /* quiet logs for the battery (the panel driver alone logged every step of a brightness fade);
     * MyToki's own still say what they did */
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_log_level_set(TAG, ESP_LOG_INFO);
    esp_log_level_set("mytoki", ESP_LOG_INFO);
#if CONFIG_PM_ENABLE
    /* Light sleep switches GPIOs to their sleep setting (CONFIG_PM_SLP_DISABLE_GPIO): these keep
     * what they are, so the panel's reset and select, the touch chip, the button, the I2C bus and the
     * amplifier don't float while the chip sleeps. */
    static const gpio_num_t KEEP[] = { GPIO_NUM_0, BSP_LCD_RST, BSP_LCD_CS, BSP_LCD_TOUCH_RST, BSP_LCD_TOUCH_INT, BSP_I2C_SCL, BSP_I2C_SDA, BSP_POWER_AMP_IO };
    for (unsigned i = 0; i < sizeof KEEP / sizeof KEEP[0]; i++) gpio_sleep_sel_dis(KEEP[i]);
    /* the chip slows to 80 MHz and light-sleeps whenever every task is waiting; Wi-Fi keeps its
     * connection, waking for the access point's beacons. Not while a computer is on the USB port
     * (CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION), so logs and flashing still work. */
    esp_pm_config_t pm = { .max_freq_mhz = 240, .min_freq_mhz = 80, .light_sleep_enable = true };
    esp_err_t pm_err = esp_pm_configure(&pm);
    if (pm_err != ESP_OK) ESP_LOGW(TAG, "power saving off: %s", esp_err_to_name(pm_err));
#endif
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    nvs_open("mytoki", NVS_READWRITE, &nvs);
    /* saving a moment later (hal_store_set); without these it saves at once, as before */
    store_mx = xSemaphoreCreateMutex();
    store_io = xSemaphoreCreateMutex();
    if (!store_mx || !store_io) { ESP_LOGW(TAG, "no memory to save later: saving at once"); store_mx = NULL; }
    else esp_register_shutdown_handler(store_flush);
    setenv("TZ", CONFIG_MYTOKI_TIMEZONE, 1);
    tzset();
    /* the chip keeps its clock through a reset, so a demo start time is applied on every boot (and
     * stays: the server's Date doesn't move it) */
    clock_good = clock_is_set() || CONFIG_MYTOKI_DEMO_TIME[0];
    if (!clock_is_set() || CONFIG_MYTOKI_DEMO_TIME[0]) {
        clock_from_build();
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        ESP_LOGI(TAG, "clock starts at %02d:%02d (%s)", tm.tm_hour, tm.tm_min, CONFIG_MYTOKI_DEMO_TIME[0] ? "demo start time" : "build time");
    }
    net_q = xQueueCreate(16, sizeof(net_msg_t));
#ifdef CONFIG_MYTOKI_SOUND
    sound_q = xQueueCreate(4, sizeof(hal_sound_t));
    voice_load();
#endif
    outbox_load();
    plan_cache_load();
    look_init();
#ifdef CONFIG_MYTOKI_BENCH
    hal_esp32_bench_mark("hal init");
#endif
}


void hal_esp32_start(void)
{
    input_q = xQueueCreate(32, sizeof(input_t));
    if (bsp_display_lock(-1) == ESP_OK) {
        input_tmr = lv_timer_create(input_timer, 5, NULL);
        bsp_display_unlock();
    }
    xTaskCreate(button_task, "mytoki-button", 4096, NULL, 5, NULL);
    xTaskCreate(net_task, "mytoki-net", 12288, NULL, 4, NULL);
    /* below everything else: it writes when nothing else wants the chip. Its stack is internal RAM
     * (a task that writes flash can't have it in PSRAM). Without it, saving is at once, as before. */
    if (store_mx && xTaskCreate(store_task, "mytoki-store", 4096, NULL, 1, &store_th) != pdPASS) {
        ESP_LOGW(TAG, "no memory for the saving task: saving at once");
        store_th = NULL;
    }
    if (sound_q) xTaskCreate(sound_task, "mytoki-sound", 8192, NULL, 3, NULL);
#ifdef CONFIG_MYTOKI_IMU
    xTaskCreate(motion_task, "mytoki-motion", 3072, NULL, 4, NULL);
#endif
#ifdef CONFIG_MYTOKI_BENCH
    hal_esp32_bench_mark("tasks started");
    bench_start();
    hal_esp32_bench_mark("bench started");
#endif
    /* last: the display's draw buffers took their internal RAM first (main.c), Wi-Fi gets the rest */
    wifi_start();
#ifdef CONFIG_MYTOKI_BENCH
    hal_esp32_bench_mark("wifi started");
#endif
    /* what is left once everything has started: internal RAM is the scarce kind (the draw buffers,
     * the Wi-Fi, the speaker and the task stacks all live there) */
    ESP_LOGI(TAG, "memory: %u KB of internal RAM free, %u KB of PSRAM",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}
