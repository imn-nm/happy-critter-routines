/*
 * MyToki on the Waveshare ESP32-S3-Touch-AMOLED-1.75C.
 *
 * The board support package brings up the CO5300 AMOLED (466 x 466, QSPI) and the CST9217
 * touch panel; display_start() hands them to LVGL. hal_esp32.c does Wi-Fi, the clock,
 * storage, the button, motion and sound.
 * Everything the child sees is device/app, the same code the simulator runs.
 */
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "bsp/touch.h"
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include "esp_pm.h"
#include "lvgl.h"
#include "mytoki.h"
#include "hal_esp32.h"
#include "hal.h"
#include <stdio.h>

static const char *TAG = "mytoki";

/* Rows per draw buffer (two of them, ~60 KB each). They live in internal RAM so the SPI driver
 * sends them straight to the panel: from PSRAM it needs 64-byte aligned chunks, which 466 px rows
 * never are, and copies each into a fresh internal buffer that soon can't be found. Bigger is
 * faster (LVGL redoes its bookkeeping for every strip): 60 rows draw a full frame in 8 strips, as
 * 64 did, for 7 KB less of the internal RAM the Wi-Fi was short of at start ("Allocate MAC register
 * memory fail", 2026-12-04). An even number: the panel takes strips that start on an even row. */
#define DRAW_ROWS 60

/* The CO5300 takes areas that start on an even pixel and end on an odd one. */
static void round_area(lv_event_t *e)
{
    lv_area_t *a = lv_event_get_param(e);
    a->x1 &= ~1;
    a->y1 &= ~1;
    a->x2 |= 1;
    a->y2 |= 1;
}

/* bsp_display_start() with our own draw buffers (the BSP's are 50 rows in PSRAM, see DRAW_ROWS)
 * and a bigger LVGL task: the whole app runs in it (the tick, the button, motion, Biscuit's
 * drawing), not just LVGL's own work. */
static uint32_t tick_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

#if CONFIG_PM_ENABLE
/* The chip idles at 80 MHz (power saving, hal_esp32.c); each frame is drawn at full speed and it
 * drops back as soon as the frame is done. */
static esp_pm_lock_handle_t draw_lock;
static void draw_fast(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_REFR_START) esp_pm_lock_acquire(draw_lock);
    else esp_pm_lock_release(draw_lock);
}
#endif

static lv_display_t *display_start(void)
{
    esp_lv_adapter_config_t adapter = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter.task_stack_size = 16 * 1024;
    /* for the battery: LVGL reads the time when it wants it (lv_tick_set_cb below) instead of a timer
     * waking the chip every millisecond, and its task waits until its next timer is due (up to half
     * a second, not 15 ms), so the chip can sleep in between */
    adapter.tick_period_ms = 1000;
    adapter.task_max_delay_ms = 500;
    if (esp_lv_adapter_init(&adapter) != ESP_OK) return NULL;
    lv_tick_set_cb(tick_ms);

    const bsp_display_config_t panel_cfg = { .max_transfer_sz = BSP_LCD_H_RES * BSP_LCD_V_RES * BSP_LCD_BITS_PER_PIXEL / 8 };
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    if (bsp_display_new(&panel_cfg, &panel, &io) != ESP_OK) return NULL;
    hal_esp32_set_panel_io(io);

    int draw_buffers = CONFIG_MYTOKI_DRAW_BUFFERS, draw_rows = DRAW_ROWS;
#ifdef CONFIG_MYTOKI_BENCH
    /* on the bench the kept value "draw" ("2x32": two buffers of 32 rows) tries another set-up
     * without a new build */
    char kept[16];
    if (hal_store_get("draw", kept, sizeof kept)) {
        int b = 0, r = 0;
        if (sscanf(kept, "%dx%d", &b, &r) == 2 && b >= 1 && b <= 2 && r >= 8 && r <= 128) { draw_buffers = b; draw_rows = r; }
    }
    ESP_LOGW(TAG, "bench draw buffers: %d of %d rows", draw_buffers, draw_rows);
#endif
    esp_lv_adapter_display_config_t disp_cfg = {
        .panel = panel,
        .panel_io = io,
        .profile = {
            .interface = ESP_LV_ADAPTER_PANEL_IF_OTHER,
            .rotation = ESP_LV_ADAPTER_ROTATE_0,
            .hor_res = BSP_LCD_H_RES,
            .ver_res = BSP_LCD_V_RES,
            .buffer_height = draw_rows,
            .use_psram = false,
            .enable_ppa_accel = false,
            .require_double_buffer = draw_buffers > 1,
        },
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
    };
    lv_display_t *disp = esp_lv_adapter_register_display(&disp_cfg);
    if (!disp) return NULL;
    lv_display_add_event_cb(disp, round_area, LV_EVENT_INVALIDATE_AREA, NULL);
#if CONFIG_PM_ENABLE
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "mytoki-draw", &draw_lock) == ESP_OK) {
        lv_display_add_event_cb(disp, draw_fast, LV_EVENT_REFR_START, NULL);
        lv_display_add_event_cb(disp, draw_fast, LV_EVENT_REFR_READY, NULL);
    }
#endif

    const bsp_display_cfg_t touch_cfg = { .touch_flags = { .swap_xy = 0, .mirror_x = 1, .mirror_y = 1 } };
    esp_lcd_touch_handle_t tp = NULL;
    if (bsp_touch_new(&touch_cfg, &tp) != ESP_OK) return NULL;
    const esp_lv_adapter_touch_config_t tc = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, tp);
    if (!esp_lv_adapter_register_touch(&tc)) return NULL;

    bsp_display_brightness_init();
    if (esp_lv_adapter_start() != ESP_OK) return NULL;
    return disp;
}

void app_main(void)
{
    hal_esp32_init();

    lv_display_t *disp = display_start();
    if (!disp) {
        ESP_LOGE(TAG, "display did not start");
        return;
    }

#ifdef CONFIG_MYTOKI_BENCH
    hal_esp32_bench_mark("display started");
#endif
    if (bsp_display_lock(-1) == ESP_OK) {
        mytoki_start();
        bsp_display_unlock();
    }
#ifdef CONFIG_MYTOKI_BENCH
    hal_esp32_bench_mark("app started");
#endif
    hal_esp32_start(); /* button, motion, network and sound tasks, then Wi-Fi */
    ESP_LOGI(TAG, "running");
}
