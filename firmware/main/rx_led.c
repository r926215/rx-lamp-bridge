#include "rx_led.h"

#include "sdkconfig.h"

#if CONFIG_RX_LED_GPIO >= 0
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

static const char *TAG = "rx_led";

#define DIM 24   // of 255: visible, but not glaring at night

typedef enum { OFF, RED, GREEN, BLUE, WHITE } colour_t;
static const uint8_t RGB[][3] = {
    [OFF] = {0, 0, 0},
    [RED] = {DIM, 0, 0},
    [GREEN] = {0, DIM, 0},
    [BLUE] = {0, 0, 2 * DIM},
    [WHITE] = {DIM, DIM, DIM},
};

#define TICK_MS 100
#define RED_ON_MS 200          // red blinks: 0.2 s on, 1.3 s off
#define RED_PERIOD_MS 1500
#define GREEN_MS 5000

static rmt_channel_handle_t s_chan;
static rmt_encoder_handle_t s_enc;
static QueueHandle_t s_q;

static volatile bool s_online;
static colour_t s_shown;

static void show(colour_t c)
{
#if CONFIG_RX_LED_RGB_ORDER
    const uint8_t data[3] = {RGB[c][0], RGB[c][1], RGB[c][2]};
#else
    const uint8_t data[3] = {RGB[c][1], RGB[c][0], RGB[c][2]};
#endif
    const rmt_transmit_config_t tx = {0};   // line stays low afterwards
    if (rmt_transmit(s_chan, s_enc, data, 3, &tx) == ESP_OK) rmt_tx_wait_all_done(s_chan, -1);
    s_shown = c;
}

static void flash(colour_t c, int times)
{
    if (s_shown != OFF) {   // a gap, so it stands out from red or green
        show(OFF);
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    for (int i = 0; i < times; i++) {
        show(c);
        vTaskDelay(pdMS_TO_TICKS(150));
        show(OFF);
        vTaskDelay(pdMS_TO_TICKS(150));
    }
}

static void led_task(void *arg)
{
    bool was_online = false;
    int red_ms = 0, green_ms = 0;
    show(OFF);
    for (;;) {
        rx_led_signal_t s;
        if (xQueueReceive(s_q, &s, pdMS_TO_TICKS(TICK_MS)) == pdTRUE) {
            if (s == RX_LED_PAIR) flash(BLUE, 3);
            else flash(WHITE, 1);
            continue;
        }
        bool online = s_online;
        if (online != was_online) {
            was_online = online;
            green_ms = online ? GREEN_MS : 0;
            red_ms = 0;
        }
        colour_t c = OFF;
        if (!online) {
            if (red_ms < RED_ON_MS) c = RED;
            red_ms = (red_ms + TICK_MS) % RED_PERIOD_MS;
        } else if (green_ms > 0) {
            c = GREEN;
            green_ms -= TICK_MS;
        }
#if CONFIG_RX_LED_GREEN_ALWAYS
        if (online) c = GREEN;
#endif
        if (c != s_shown) show(c);
    }
}

static esp_err_t setup(void)
{
    const rmt_tx_channel_config_t ch = {
        .gpio_num = CONFIG_RX_LED_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,   // 1 tick = 0.1 us
        .mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL,
        .trans_queue_depth = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&ch, &s_chan), TAG, "channel");
    const rmt_bytes_encoder_config_t enc = {
        .bit0 = {.duration0 = 3, .level0 = 1, .duration1 = 9, .level1 = 0},
        .bit1 = {.duration0 = 9, .level0 = 1, .duration1 = 3, .level1 = 0},
        .flags.msb_first = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_bytes_encoder(&enc, &s_enc), TAG, "encoder");
    ESP_RETURN_ON_ERROR(rmt_enable(s_chan), TAG, "enable");
    return ESP_OK;
}

void rx_led_init(void)
{
    if (setup() != ESP_OK) return;   // the lamp still works without the LED
    QueueHandle_t q = xQueueCreate(2, sizeof(rx_led_signal_t));
    if (!q) return;
    s_q = q;
    if (xTaskCreate(led_task, "rx_led", 3072, NULL, 3, NULL) != pdPASS) ESP_LOGE(TAG, "no task");
}

void rx_led_signal(rx_led_signal_t s)
{
    if (s_q) xQueueSend(s_q, &s, 0);   // full = already flashing, skip
}

void rx_led_set_online(bool online) { s_online = online; }

#else
void rx_led_init(void) {}
void rx_led_signal(rx_led_signal_t s) { (void)s; }
void rx_led_set_online(bool online) { (void)online; }
#endif
