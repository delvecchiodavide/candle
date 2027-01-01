// Microphone and speaker: ES8311 codec + I2S in both directions.
#include "audio.h"
#include "pins.h"
#include "song.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "audio";
static i2s_chan_handle_t s_rx, s_tx;
static TaskHandle_t s_singer;
static atomic_bool s_want, s_singing;
static blow_info_t s_info;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

#define VOLUME 0xB2     // 0xBF = full, each step is half a decibel

// {register, value}: 16 kHz, 256x external clock, 16-bit I2S, codec as slave.
// Register meanings from Espressif's ES8311 driver (esp-bsp, Apache-2.0).
static const uint8_t k_codec[][2] = {
    {0x00, 0x00}, {0x00, 0x80},                              // end of reset, start
    {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10},  // clocks and dividers
    {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF},
    {0x09, 0x0C}, {0x0A, 0x0C},                              // 16 bit
    {0x0D, 0x01}, {0x0E, 0x02},                              // powers up the analog section and ADC
    {0x14, 0x1A}, {0x16, 0x00}, {0x17, 0xBF},                // microphone, low gain: a blow is loud
    {0x1C, 0x6A},                                            // no equalizer, removes the DC offset
    {0x12, 0x00}, {0x13, 0x10}, {0x37, 0x08}, {0x31, 0x00},  // powers up the DAC and output, unmuted
    {0x32, VOLUME},
};

static esp_err_t codec_init(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    i2c_master_bus_config_t bc = {.i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
                                  .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bc, &bus), TAG, "I2C bus");
    i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = ES8311_ADDR, .scl_speed_hz = 100000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dc, &dev), TAG, "I2C device");

    const uint8_t reset[2] = {0x00, 0x1F};
    ESP_RETURN_ON_ERROR(i2c_master_transmit(dev, reset, 2, 100), TAG, "codec not responding");
    vTaskDelay(pdMS_TO_TICKS(20));
    for (size_t i = 0; i < sizeof k_codec / sizeof k_codec[0]; i++)
        ESP_RETURN_ON_ERROR(i2c_master_transmit(dev, k_codec[i], 2, 100), TAG, "register %02x", k_codec[i][0]);
    return ESP_OK;
}

static void mic_task(void *arg)
{
    (void)arg;
    static int16_t raw[BLOW_FRAME * 2], buf[BLOW_FRAME];      // raw: left, right, left...
    int skip = BLOW_RATE / BLOW_FRAME / 2;      // half a second to settle
    for (;;) {
        size_t got = 0;
        if (i2s_channel_read(s_rx, raw, sizeof raw, &got, pdMS_TO_TICKS(500)) != ESP_OK || got != sizeof raw) continue;
        for (int i = 0; i < BLOW_FRAME; i++) buf[i] = raw[2 * i];
        blow_info_t r = blow_process(buf);
        if (skip > 0) { skip--; r.strength = 0; }
#if TRACE
        static int64_t t0; static int count, differ;
        for (int i = 0; i < BLOW_FRAME; i++) differ += raw[2 * i] != raw[2 * i + 1];
        if (++count == 125) {
            int64_t t = esp_timer_get_time();
            printf("RATE %.0f Hz, samples differing between channels %d/%d\n", count * BLOW_FRAME * 1e6 / (t - t0), differ, count * BLOW_FRAME);
            t0 = t; count = differ = 0;
        }
        printf("T %.1f %.2f %.2f %.2f\n", r.level_db, r.low_ratio, r.tonal, r.strength);
#endif
        portENTER_CRITICAL(&s_mux);
        s_info = r;
        portEXIT_CRITICAL(&s_mux);
    }
}

// Plays on request. The amplifier is on only during the song.
static void singer_task(void *arg)
{
    (void)arg;
    static int16_t mono[BLOW_FRAME], out[BLOW_FRAME * 2];
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!s_want) continue;
        s_singing = true;
        gpio_set_level(PIN_AMP_EN, 1);
        vTaskDelay(pdMS_TO_TICKS(30));
        song_start();
        int silence = 8;                    // drains the DMA before switching off
        while (song_active() || silence-- > 0) {
            if (!s_want) song_stop();
            song_render(mono, BLOW_FRAME);
            for (int i = 0; i < BLOW_FRAME; i++) out[2 * i] = out[2 * i + 1] = mono[i];
            size_t done;
            if (i2s_channel_write(s_tx, out, sizeof out, &done, pdMS_TO_TICKS(500)) != ESP_OK) break;
        }
        gpio_set_level(PIN_AMP_EN, 0);
        s_want = false;
        s_singing = false;
    }
}

void audio_sing(bool on)
{
    s_want = on;
    if (on && s_singer) xTaskNotifyGive(s_singer);
}
bool audio_singing(void) { return s_singing; }

esp_err_t audio_start(void)
{
    gpio_config_t amp = {.pin_bit_mask = 1ULL << PIN_AMP_EN, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&amp), TAG, "amplifier");
    gpio_set_level(PIN_AMP_EN, 0);

    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;       // outputs silence when there is no song
    ESP_RETURN_ON_ERROR(i2s_new_channel(&cc, &s_tx, &s_rx), TAG, "I2S channel");
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(BLOW_RATE),       // MCLK = 256 x 16 kHz
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_WS, .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN},
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &sc), TAG, "I2S output");
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_rx, &sc), TAG, "I2S input");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_tx), TAG, "I2S start");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_rx), TAG, "I2S start");   // the codec needs the clock already running
    ESP_RETURN_ON_ERROR(codec_init(), TAG, "codec");

    blow_reset();
    if (xTaskCreatePinnedToCore(singer_task, "singer", 4096, NULL, 9, &s_singer, 0) != pdPASS) return ESP_ERR_NO_MEM;
    return xTaskCreatePinnedToCore(mic_task, "mic", 4096, NULL, 10, NULL, 0) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

blow_info_t audio_blow(void)
{
    portENTER_CRITICAL(&s_mux);
    blow_info_t r = s_info;
    portEXIT_CRITICAL(&s_mux);
    return r;
}
