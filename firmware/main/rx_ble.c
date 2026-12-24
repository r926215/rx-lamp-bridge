#include "rx_ble.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "rx_protocol.h"
#include "sdkconfig.h"

static const char *TAG = "rx_ble";

#define MAX_SLOTS 16          // dev_id 1..15 (+0xFF folded into slot 0)

typedef struct {
    uint8_t dev_id, key, args[3];
} rx_job_t;

typedef struct {
    bool dirty;
    uint8_t args[3];
} slot_t;

static uint8_t s_addr[4];
static uint8_t s_pid;
static rx_heard_cb_t s_heard_cb;
static QueueHandle_t s_raw_q;
static SemaphoreHandle_t s_mtx;
static TaskHandle_t s_task;
static slot_t s_onoff[MAX_SLOTS], s_bri[MAX_SLOTS], s_cct[MAX_SLOTS];
static uint8_t s_onoff_key[MAX_SLOTS];
static volatile bool s_want_scan, s_sniff, s_our_adv;

static int slot_of(uint8_t dev) { return dev == RX_DEV_ALL ? 0 : (dev & 0x0F); }
static uint8_t dev_of(int slot) { return slot == 0 ? RX_DEV_ALL : (uint8_t)slot; }

// ---------------------------------------------------------------- sending
static int adv_cb(struct ble_gap_event *ev, void *arg) { return 0; }

static bool send_now(uint8_t dev, uint8_t key, const uint8_t args[3])
{
    if (!ble_hs_synced()) {
        ESP_LOGW(TAG, "BLE host not ready, dropping key 0x%02X", key);
        return false;
    }
    if (ble_gap_adv_active() && !s_our_adv) {
        // Matter (CHIPoBLE) is advertising, i.e. a commissioning window is open.
        ESP_LOGW(TAG, "BLE busy with Matter commissioning, dropping key 0x%02X", key);
        return false;
    }
    uint8_t own_type;
    if (ble_hs_id_infer_auto(0, &own_type) != 0) own_type = BLE_OWN_ADDR_PUBLIC;

    uint8_t pid = ++s_pid;   // the app increments before use, wraps at 255
    uint32_t rnd = (uint32_t)(esp_timer_get_time() / 1000);
    uint8_t pkt[2][RX_PKT_LEN];
    for (int m = 0; m < 2; m++) rx_encode(m, s_addr, dev, pid, key, args, rnd, 0x1A, pkt[m]);

    struct ble_gap_adv_params p = {0};
    p.conn_mode = BLE_GAP_CONN_MODE_NON;   // nobody should connect to us
    p.disc_mode = BLE_GAP_DISC_MODE_NON;   // we provide our own Flags AD
    p.itvl_min = p.itvl_max = BLE_GAP_ADV_ITVL_MS(CONFIG_RX_ADV_INTERVAL_MS);

    ESP_LOGI(TAG, "send dev=%u key=0x%02X args=%02X %02X %02X pid=%u", dev, key, args[0],
             args[1], args[2], pid);
    bool ok = true;
    for (int r = 0; r < CONFIG_RX_REPEATS && ok; r++) {
        for (int m = 0; m < 2; m++) {
            if (s_our_adv) ble_gap_adv_stop();
            int rc = ble_gap_adv_set_data(pkt[m], RX_PKT_LEN);
            if (rc == 0) rc = ble_gap_adv_start(own_type, NULL, BLE_HS_FOREVER, &p, adv_cb, NULL);
            if (rc != 0) {
                ESP_LOGE(TAG, "adv start failed rc=%d", rc);
                ok = false;
                break;
            }
            s_our_adv = true;
            vTaskDelay(pdMS_TO_TICKS(CONFIG_RX_HOLD_MS));
        }
    }
    if (s_our_adv) {
        ble_gap_adv_stop();
        s_our_adv = false;
    }
    return ok;
}

static bool take_slot(slot_t *tab, int i, uint8_t out[3])
{
    bool d;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    d = tab[i].dirty;
    if (d) {
        memcpy(out, tab[i].args, 3);
        tab[i].dirty = false;
    }
    xSemaphoreGive(s_mtx);
    return d;
}

// ---------------------------------------------------------------- scanning
static uint8_t s_last_seen[9];
static int64_t s_last_seen_us;

static void handle_adv(const uint8_t *data, uint8_t len)
{
    uint8_t pkt[RX_PKT_LEN];
    rx_cmd_t c;
    if (!rx_extract(data, len, pkt) || !rx_decode(pkt, &c)) return;
    if (memcmp(c.addr, s_addr, 4) == 0) return;   // our own echo
    // The app repeats every command ~10 times (2 variants x 5): handle it once.
    uint8_t sig[9] = {c.addr[0], c.addr[1], c.addr[2], c.addr[3], c.dev_id, c.pid, c.key,
                      c.args[1], c.args[2]};
    int64_t now = esp_timer_get_time();
    if (memcmp(sig, s_last_seen, 9) == 0 && now - s_last_seen_us < 3000000) return;
    memcpy(s_last_seen, sig, 9);
    s_last_seen_us = now;
    if (s_sniff) {
        printf("rx heard: addr=%02x%02x%02x%02x dev_id=%u key=0x%02X args=%02X %02X %02X pid=%u\n",
               c.addr[0], c.addr[1], c.addr[2], c.addr[3], c.dev_id, c.key, c.args[0],
               c.args[1], c.args[2], c.pid);
    }
    if (s_heard_cb) s_heard_cb(c.addr, c.dev_id, c.key, c.args);
}

static int disc_cb(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
        handle_adv(ev->disc.data, ev->disc.length_data);
        break;
#if CONFIG_BT_NIMBLE_EXT_ADV
    case BLE_GAP_EVENT_EXT_DISC:
        handle_adv(ev->ext_disc.data, ev->ext_disc.length_data);
        break;
#endif
    default:
        break;
    }
    return 0;
}

static void manage_scan(void)
{
    if (!ble_hs_synced()) return;
    bool chip_adv = ble_gap_adv_active() && !s_our_adv;
    bool want = (s_want_scan || s_sniff) && !chip_adv;
    if (want && !ble_gap_disc_active()) {
        uint8_t own_type;
        if (ble_hs_id_infer_auto(0, &own_type) != 0) own_type = BLE_OWN_ADDR_PUBLIC;
        struct ble_gap_disc_params dp = {0};
        dp.passive = 1;              // listen only, never send scan requests
        dp.filter_duplicates = 0;
        dp.itvl = 0x60;              // 60 ms
        dp.window = 0x30;            // 30 ms: leaves air time for Wi-Fi
        int rc = ble_gap_disc(own_type, BLE_HS_FOREVER, &dp, disc_cb, NULL);
        if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "scan start rc=%d", rc);
    } else if (!want && ble_gap_disc_active()) {
        ble_gap_disc_cancel();
    }
}

// ---------------------------------------------------------------- worker task
static void rx_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        rx_job_t job;
        while (xQueueReceive(s_raw_q, &job, 0) == pdTRUE) send_now(job.dev_id, job.key, job.args);
        for (int i = 0; i < MAX_SLOTS; i++) {
            uint8_t a[3];
            // order matters: switch on first, then brightness and colour temperature
            if (take_slot(s_onoff, i, a)) send_now(dev_of(i), s_onoff_key[i], a);
            if (take_slot(s_bri, i, a)) send_now(dev_of(i), RX_KEY_BRIGHTNESS, a);
            if (take_slot(s_cct, i, a)) send_now(dev_of(i), RX_KEY_CCT, a);
        }
        manage_scan();
    }
}

// ---------------------------------------------------------------- API
void rx_ble_init(const uint8_t our_addr[4], rx_heard_cb_t heard_cb)
{
    memcpy(s_addr, our_addr, 4);
    s_pid = (uint8_t)esp_random();   // the app restarts at 0; any start value works
    s_heard_cb = heard_cb;
    s_mtx = xSemaphoreCreateMutex();
    s_raw_q = xQueueCreate(8, sizeof(rx_job_t));
    xTaskCreate(rx_task, "rx_ble", 4096, NULL, 5, &s_task);
}

void rx_ble_set_addr(const uint8_t our_addr[4]) { memcpy(s_addr, our_addr, 4); }

void rx_ble_send(uint8_t dev, uint8_t key, const uint8_t args[3])
{
    int i = slot_of(dev);
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    if (key == RX_KEY_ON || key == RX_KEY_OFF) {
        s_onoff_key[i] = key;
        memcpy(s_onoff[i].args, args, 3);
        s_onoff[i].dirty = true;
    } else if (key == RX_KEY_BRIGHTNESS) {
        memcpy(s_bri[i].args, args, 3);
        s_bri[i].dirty = true;
    } else if (key == RX_KEY_CCT) {
        memcpy(s_cct[i].args, args, 3);
        s_cct[i].dirty = true;
    }
    xSemaphoreGive(s_mtx);
    if (key != RX_KEY_ON && key != RX_KEY_OFF && key != RX_KEY_BRIGHTNESS && key != RX_KEY_CCT) {
        rx_ble_send_raw(dev, key, args);
        return;
    }
    xTaskNotifyGive(s_task);
}

void rx_ble_send_raw(uint8_t dev, uint8_t key, const uint8_t args[3])
{
    rx_job_t j = {.dev_id = dev, .key = key};
    memcpy(j.args, args, 3);
    xQueueSend(s_raw_q, &j, pdMS_TO_TICKS(100));
    xTaskNotifyGive(s_task);
}

void rx_ble_set_scanning(bool want)
{
    s_want_scan = want;
    if (s_task) xTaskNotifyGive(s_task);
}

void rx_ble_set_sniff(bool on)
{
    s_sniff = on;
    if (s_task) xTaskNotifyGive(s_task);
}
