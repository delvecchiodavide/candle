// Blow out the candle - firmware written from scratch for the SpotPear Ball.
// No Wi-Fi, no Bluetooth, no stored data: the microphone is only used to
// measure the blow, and every audio block is overwritten after 16 ms.
#include "audio.h"
#include "lcd.h"
#include "pins.h"
#include "power.h"
#include "scene.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define FRAME_MS   25
#define BRIGHT     80
#define DIM        12
#define DIM_AFTER  60.0f        // seconds without blows or button presses
#define OFF_AFTER  300.0f
#define SING_AFTER 0.8f         // together with the confetti

static const char *TAG = "candle";

static void show_task(void *arg)
{
    (void)arg;
    uint8_t *albedo = heap_caps_malloc(SCENE_ALBEDO_BYTES, MALLOC_CAP_SPIRAM);
    uint16_t *fb[2];
    for (int i = 0; i < 2; i++) fb[i] = heap_caps_malloc(SCENE_W * SCENE_H * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!albedo || !fb[0] || !fb[1]) { ESP_LOGE(TAG, "out of memory"); abort(); }

    scene_init(albedo);
    lcd_init();

    int cur = 0, down = 0, frames = 0, bright = -1;
    int64_t last = esp_timer_get_time(), last_log = last, draw_us = 0;
    float idle = 0, deaf = 0, out_for = -1;     // out_for < 0: no song scheduled
#if TRACE
    float selftest = 3;     // self-test: plays once on its own
#endif
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        int64_t now = esp_timer_get_time();
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        // while singing, the microphone hears the speaker: that is not a blow
        blow_info_t mic = audio_blow();
        deaf = audio_singing() ? 0.3f : deaf - dt;
        if (deaf > 0) { mic.strength = 0; idle = 0; }
        down = gpio_get_level(PIN_BOOT) == 0 ? down + 1 : 0;
        if (down == 2) { scene_press(); audio_sing(false); out_for = -1; ESP_LOGI(TAG, "button"); }
        idle = (down || mic.strength > 0.3f) ? 0 : idle + dt;

        bool was_lit = scene_is_lit();
        scene_step(dt, mic.strength);
        if (was_lit && !scene_is_lit()) { out_for = 0; ESP_LOGI(TAG, "blown out!"); }
        if (out_for >= 0 && (out_for += dt) >= SING_AFTER) { out_for = -1; audio_sing(true); }
        scene_keep_party(audio_singing());
#if TRACE
        if (selftest > 0 && (selftest -= dt) <= 0) { ESP_LOGI(TAG, "speaker self-test"); audio_sing(true); }
#endif

        scene_render(fb[cur]);
        draw_us += esp_timer_get_time() - now;
        lcd_send(fb[cur]);
        cur ^= 1;
        frames++;

        int want = idle > DIM_AFTER ? DIM : BRIGHT;
        if (want != bright) lcd_backlight(bright = want);      // after the first frame: no white flash
        if (idle > OFF_AFTER && !power_on_computer()) { lcd_off(); power_off(); }

        if (TRACE && now - last_log >= 1000000) {     // test builds only
            ESP_LOGI(TAG, "db=%.1f low=%.2f tonal=%.2f blow=%.2f fps=%.0f draw=%.1fms", mic.level_db, mic.low_ratio,
                     mic.tonal, mic.strength, frames * 1e6 / (now - last_log), draw_us / 1000.0 / frames);
            last_log = now; frames = 0; draw_us = 0;
        }
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(FRAME_MS))) { vTaskDelay(1); wake = xTaskGetTickCount(); }
    }
}

void app_main(void)
{
    power_init();
    esp_err_t err = audio_start();
    if (err != ESP_OK) ESP_LOGE(TAG, "audio unavailable: %s", esp_err_to_name(err));   // the candle still shows
    xTaskCreatePinnedToCore(show_task, "show", 8192, NULL, 5, NULL, 1);
}
