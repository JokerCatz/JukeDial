// SPDX-License-Identifier: LGPL-2.1-or-later
#include "deep_sleep.h"
#if BSP_HAS_DEEPSLEEP
#include <stdio.h>
#include "bsp/bsp_audio.h"
#include "bsp/bsp_display.h"
#include "bsp/bsp_pins.h"
#include "bsp/bsp_sdcard.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "audio_svc.h"
#include "i18n.h"
#include "player_ctl.h"
#include "power_svc.h"
#include "usb_dac.h"
#include "ui/font.h"
#include "ui/screens.h"
#include "ui/ui.h"

void sysmode_store_state(void);   /* what plays (cfg "resume"), the fx state, the games, cfg saved now: the part of a restart that keeps the user's place; no restart */
extern bool usb_serial_jtag_is_connected(void);   /* wrapped in usj_link.c */

#define WAKE_MASK ((1ULL << BSP_PIN_KNOB_A) | (1ULL << BSP_PIN_KNOB_B))

static EXT_RAM_BSS_ATTR pc_apo_t s_apo;
static EXT_RAM_BSS_ATTR uint32_t s_last_ms;
static EXT_RAM_BSS_ATTR bool s_started, s_busy;
static EXT_RAM_BSS_ATTR char s_msg[96];   /* the page keeps the pointer while it is up */

/* Runs on a task with its stack in INTERNAL RAM (xTaskCreate, not WithCaps): the sleep suspends the external-memory cache, a PSRAM stack would fault.
 * The other core is stalled by IDF through __wrap_esp_ipc_isr_stall_other_cpu (core_park.c), with its branch predictor off first. */
static void sleep_task(void *arg)
{
    const bool page = arg != NULL;
    vTaskDelay(pdMS_TO_TICKS(page ? 1200 : 300));          /* the message draws */
    audio_svc_stop(false);
    vTaskDelay(pdMS_TO_TICKS(300));
    bsp_audio_power_down();                                /* no-op on the round board */
    bsp_sdcard_unmount();
    bsp_display_backlight_set(0);
    for (int i = 0; i < 300 && (!gpio_get_level(BSP_PIN_KNOB_A) || !gpio_get_level(BSP_PIN_KNOB_B)); i++) vTaskDelay(pdMS_TO_TICKS(10));   /* a knob held low would wake it at once */
    esp_err_t e = esp_sleep_enable_ext1_wakeup_io(WAKE_MASK, ESP_EXT1_WAKEUP_ANY_LOW);
    printf("APP sleep wake enable rc=%d\n", (int)e);
    if (e == ESP_OK) {
        printf("APP sleep deep sleep now\n");
        vTaskDelay(pdMS_TO_TICKS(50));                     /* the line leaves the USB serial */
        esp_deep_sleep_start();
    }
    printf("APP sleep did not happen: staying up\n");
    bsp_display_backlight_set(60);
    s_busy = false;
    vTaskDelete(NULL);
}

void deep_sleep_now(const char *msg)
{
    if (s_busy) return;
    s_busy = true;
    sysmode_store_state();
    if (msg) ui_push_message(msg);
    xTaskCreate(sleep_task, "dsleep", 4096, msg ? (void *)1 : NULL, 5, NULL);
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    const uint32_t now = lv_tick_get();
    const uint32_t dt = s_last_ms ? now - s_last_ms : 0;
    s_last_ms = now ? now : 1;
    if (s_busy) return;
    const bool ext = power_svc_state() == PC_PWR_USB || usb_dac_present() || usb_serial_jtag_is_connected();   /* something is plugged in: never sleep */
    const now_ops_t *o = player_ctl_now();
    const bool playing = o && o->playing && o->playing();
    const int min = pc_apo_norm(cfg_int("autooff", PC_APO_DEFAULT_MIN));
    if (pc_apo_tick(&s_apo, min, dt, playing, ext, ui_input_idle_ms())) {
        snprintf(s_msg, sizeof s_msg, T(S_AUTO_SLEEP_MSG) /* Idle for %d min: going to sleep */, min);
        deep_sleep_now(ui_screen_on() ? s_msg : NULL);
    }
}

void deep_sleep_policy_start(void)
{
    if (s_started) return;
    s_started = true;
    lv_timer_create(tick_cb, 1000, NULL);
}
#else
void deep_sleep_policy_start(void) {}
void deep_sleep_now(const char *msg) { (void)msg; }
#endif
