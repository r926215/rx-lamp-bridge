// rx-matter: one ESP32 that is a Matter (Wi-Fi) light for Google Home / Nest Audio and,
// on the other side, a BLE remote for lamps driven by the rx_lightcontrol app.
//
//   Nest Audio --Matter/Wi-Fi--> ESP32 --BLE advertising--> lamp
//   phone app  --BLE advertising--> lamp, and the ESP32 listens to keep Google in sync
//
// Based on esp-matter examples/light (release/v1.6.1).

#include <esp_console.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_random.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <driver/gpio.h>
#include <esp_matter.h>
#if CONFIG_ENABLE_CHIP_SHELL
#include <esp_matter_console.h>
#include <linenoise/linenoise.h>
#endif
#include <app-common/zap-generated/ids/Attributes.h>
#include <app-common/zap-generated/ids/Clusters.h>
#include <app/server/Server.h>
#include <platform/CHIPDeviceLayer.h>
#include <platform/CommissionableDataProvider.h>
#include <crypto/CHIPCryptoPAL.h>
#include <esp_matter_providers.h>
// the header moved between connectedhomeip versions
#if __has_include(<setup_payload/OnboardingCodesUtil.h>)
#include <setup_payload/OnboardingCodesUtil.h>
#else
#include <app/server/OnboardingCodesUtil.h>
#endif

#include "rx_ble.h"
#include "rx_button.h"
#include "rx_led.h"
#include "rx_protocol.h"
#include "rx_wave.h"

static const char *TAG = "rx_matter";

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;
using chip::DeviceLayer::PlatformMgr;

#define N_LIGHTS CONFIG_RX_NUM_LIGHTS
#define MIREDS_COOL 154   // 6500 K
#define MIREDS_WARM 370   // 2700 K
#define LEVEL_SETTLE_MS 50

// One entry per lamp. dev_id is the number *our* remote uses for it; follow_* is the
// phone app's (address, dev_id) for the same lamp, so we can mirror its commands.
typedef struct {
    uint16_t endpoint_id;
    uint8_t dev_id;
    bool follow_set;
    uint8_t follow_addr[4];
    uint8_t follow_dev;
    bool on;   // last known state, to avoid sending brightness to a lamp that is off
    uint8_t level;        // latest Matter CurrentLevel, 0 = not seen yet
    uint8_t lamp_level;   // level the lamp itself was last set to, 0 = unknown
    bool level_pending;   // level_settled() is scheduled
} light_t;

static light_t s_lights[N_LIGHTS];
static uint8_t s_addr[4];
static bool s_commissioned;  // added to Google Home (or another Matter controller)
static bool s_from_remote;   // true while we mirror a heard command into Matter

// ------------------------------------------------------------ setup code (passcode / discriminator)
// Matter's test defaults are passcode 20202021 and discriminator 3840. With
// CONFIG_CUSTOM_COMMISSIONABLE_DATA_PROVIDER=y we hand esp-matter our own values from menuconfig.
#if CONFIG_CUSTOM_COMMISSIONABLE_DATA_PROVIDER
static bool passcode_ok(uint32_t p)
{
    // the spec forbids these: too easy to guess
    static const uint32_t bad[] = {0,        11111111, 22222222, 33333333, 44444444, 55555555,
                                   66666666, 77777777, 88888888, 99999999, 12345678, 87654321};
    if (p > 99999998) return false;
    for (uint32_t b : bad)
        if (p == b) return false;
    return true;
}

class RxCommissionableData : public chip::DeviceLayer::CommissionableDataProvider
{
public:
    CHIP_ERROR Init(uint32_t passcode, uint16_t discriminator)
    {
        mPasscode = passcode;
        mDiscriminator = discriminator;
        chip::Crypto::Spake2pVerifier v;
        CHIP_ERROR e = v.Generate(kIterations, chip::ByteSpan(mSalt, sizeof(mSalt)), mPasscode);
        if (e != CHIP_NO_ERROR) return e;
        chip::MutableByteSpan out(mVerifier, sizeof(mVerifier));
        e = v.Serialize(out);
        mVerifierLen = out.size();
        return e;
    }
    CHIP_ERROR GetSetupDiscriminator(uint16_t &d) override
    {
        d = mDiscriminator;
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR SetSetupDiscriminator(uint16_t d) override
    {
        mDiscriminator = d;
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR GetSpake2pIterationCount(uint32_t &n) override
    {
        n = kIterations;
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR GetSpake2pSalt(chip::MutableByteSpan &buf) override
    {
        return chip::CopySpanToMutableSpan(chip::ByteSpan(mSalt, sizeof(mSalt)), buf);
    }
    CHIP_ERROR GetSpake2pVerifier(chip::MutableByteSpan &buf, size_t &len) override
    {
        len = mVerifierLen;
        return chip::CopySpanToMutableSpan(chip::ByteSpan(mVerifier, mVerifierLen), buf);
    }
    CHIP_ERROR GetSetupPasscode(uint32_t &p) override
    {
        p = mPasscode;
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR SetSetupPasscode(uint32_t) override { return CHIP_ERROR_NOT_IMPLEMENTED; }

private:
    static constexpr uint32_t kIterations = 1000;
    uint8_t mSalt[16] = {'r', 'x', '-', 'm', 'a', 't', 't', 'e', 'r', ' ', 's', 'a', 'l', 't', '0', '1'};
    uint8_t mVerifier[chip::Crypto::kSpake2p_VerifierSerialized_Length];
    size_t mVerifierLen = 0;
    uint32_t mPasscode = 0;
    uint16_t mDiscriminator = 0;
};
static RxCommissionableData s_commissionable;

static void setup_commissionable_data(void)
{
    uint32_t pc = CONFIG_RX_SETUP_PASSCODE;
    if (!passcode_ok(pc)) {
        ESP_LOGE(TAG, "passcode %08lu is not allowed by Matter, using 20202021", (unsigned long)pc);
        pc = 20202021;
    }
    if (s_commissionable.Init(pc, CONFIG_RX_SETUP_DISCRIMINATOR) != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "could not build the SPAKE2+ verifier");
        abort();
    }
    esp_matter::set_custom_commissionable_data_provider(&s_commissionable);
}
#endif

// Prints passcode, discriminator, VID/PID, the QR code text and the 11-digit manual code.
static void print_setup_codes(void)
{
    uint32_t pc = 0;
    uint16_t disc = 0;
    PlatformMgr().LockChipStack();
    CHIP_ERROR err = chip::DeviceLayer::GetCommissionableDataProvider()->GetSetupPasscode(pc);
    if (err == CHIP_NO_ERROR) err = chip::DeviceLayer::GetCommissionableDataProvider()->GetSetupDiscriminator(disc);
    PlatformMgr().UnlockChipStack();
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "could not read the setup code: %" CHIP_ERROR_FORMAT, err.Format());
        return;
    }
    ESP_LOGI(TAG, "setup: passcode %08lu, discriminator %u, VID 0x%04X, PID 0x%04X", (unsigned long)pc, disc,
             CONFIG_DEVICE_VENDOR_ID, CONFIG_DEVICE_PRODUCT_ID);
    PlatformMgr().LockChipStack();
    PrintOnboardingCodes(chip::RendezvousInformationFlags(chip::RendezvousInformationFlag::kBLE));
    PlatformMgr().UnlockChipStack();
}

// ------------------------------------------------------------ value mapping
static uint16_t level_to_rx(uint8_t level)   // Matter 1..254 -> app 1..1000
{
    int v = (level * 1000 + 127) / 254;
    return v < 1 ? 1 : (v > 1000 ? 1000 : v);
}
static uint8_t rx_to_level(uint16_t v)
{
    int l = (v * 254 + 500) / 1000;
    return l < 1 ? 1 : (l > 254 ? 254 : l);
}
static uint16_t mireds_to_rx(uint16_t m)      // linear in kelvin, 2700..6500 K
{
    if (m < MIREDS_COOL) m = MIREDS_COOL;
    if (m > MIREDS_WARM) m = MIREDS_WARM;
    int k = 1000000 / m;
    int v = (k - 2700) * 1000 / (6500 - 2700);
    v = v < 0 ? 0 : (v > 1000 ? 1000 : v);
#if CONFIG_RX_CCT_WARM_IS_0
    return v;
#else
    return 1000 - v;
#endif
}
static uint16_t rx_to_mireds(uint16_t v)
{
#if !CONFIG_RX_CCT_WARM_IS_0
    v = 1000 - v;
#endif
    int k = 2700 + v * (6500 - 2700) / 1000;
    return 1000000 / k;
}
static void args16(uint16_t v, uint8_t a[3]) { a[0] = 0; a[1] = v >> 8; a[2] = v & 0xFF; }

static light_t *light_by_endpoint(uint16_t ep)
{
    for (int i = 0; i < N_LIGHTS; i++)
        if (s_lights[i].endpoint_id == ep) return &s_lights[i];
    return nullptr;
}

// ------------------------------------------------------------ NVS
static void nvs_load(void)
{
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open("rxlight", NVS_READWRITE, &h));
    size_t len = 4;
    if (nvs_get_blob(h, "addr", s_addr, &len) != ESP_OK || len != 4) {
        esp_fill_random(s_addr, 4);   // our own remote address, like the app's first pairing
        nvs_set_blob(h, "addr", s_addr, 4);
        nvs_commit(h);
        ESP_LOGI(TAG, "generated new remote address");
    }
    for (int i = 0; i < N_LIGHTS; i++) {
        char key[8];
        snprintf(key, sizeof(key), "f%d", i);
        uint8_t b[5];
        len = 5;
        if (nvs_get_blob(h, key, b, &len) == ESP_OK && len == 5) {
            s_lights[i].follow_set = true;
            memcpy(s_lights[i].follow_addr, b, 4);
            s_lights[i].follow_dev = b[4];
        }
    }
    nvs_close(h);
}

static void nvs_save_follow(int i)
{
    nvs_handle_t h;
    char key[8];
    snprintf(key, sizeof(key), "f%d", i);
    if (nvs_open("rxlight", NVS_READWRITE, &h) != ESP_OK) return;
    if (s_lights[i].follow_set) {
        uint8_t b[5];
        memcpy(b, s_lights[i].follow_addr, 4);
        b[4] = s_lights[i].follow_dev;
        nvs_set_blob(h, key, b, 5);
    } else {
        nvs_erase_key(h, key);
    }
    nvs_commit(h);
    nvs_close(h);
}

static void nvs_save_addr(void)
{
    nvs_handle_t h;
    if (nvs_open("rxlight", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "addr", s_addr, 4);
    nvs_commit(h);
    nvs_close(h);
}

// ------------------------------------------------------------ Matter -> lamp
// On/Off commands also move CurrentLevel in the Matter SDK: off goes to level 1 just before
// OnOff becomes false, on starts at level 1 and then jumps to the final level. Forwarding those
// steps makes the lamp dim before it switches off (and remember level 1 for the next "on").
// So wait a moment and only send the level that is left, if the lamp doesn't have it already.
static void level_settled(chip::System::Layer *, void *ctx)   // runs on the Matter thread
{
    light_t *l = (light_t *)ctx;
    l->level_pending = false;
    if (!l->on || l->level == 0 || l->level == l->lamp_level) return;
    uint8_t a[3];
    args16(level_to_rx(l->level), a);
    rx_ble_send(l->dev_id, RX_KEY_BRIGHTNESS, a);
    l->lamp_level = l->level;
}

static void cancel_level(light_t *l)
{
    chip::DeviceLayer::SystemLayer().CancelTimer(level_settled, l);
    l->level_pending = false;
}

// Doesn't restart a running timer, so a slow Matter transition still updates the lamp on the way.
static void schedule_level(light_t *l)
{
    if (l->level_pending) return;
    l->level_pending = chip::DeviceLayer::SystemLayer().StartTimer(
                           chip::System::Clock::Milliseconds32(LEVEL_SETTLE_MS), level_settled, l) == CHIP_NO_ERROR;
    if (!l->level_pending) ESP_LOGE(TAG, "could not schedule the brightness update");
}

static esp_err_t app_attribute_update_cb(callback_type_t type, uint16_t endpoint_id,
                                         uint32_t cluster_id, uint32_t attribute_id,
                                         esp_matter_attr_val_t *val, void *priv_data)
{
    if (type != PRE_UPDATE) return ESP_OK;
    light_t *l = light_by_endpoint(endpoint_id);
    if (!l) return ESP_OK;
    if (cluster_id == LevelControl::Id && attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
        l->level = val->val.u8;
        if (s_from_remote) l->lamp_level = l->level;   // the phone app already set the lamp
    }
    if (s_from_remote) return ESP_OK;
    uint8_t a[3] = {0, 0, 0};

    if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
        l->on = val->val.b;
        rx_led_signal(RX_LED_COMMAND);   // Google, wave and button all come through here
        rx_ble_send(l->dev_id, l->on ? RX_KEY_ON : RX_KEY_OFF, a);
        cancel_level(l);
        if (l->on) schedule_level(l);   // the level may have changed while the lamp was off
    } else if (cluster_id == LevelControl::Id &&
               attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
        if (l->on) schedule_level(l);   // Matter may change the level of a lamp that is off; don't wake it
    } else if (cluster_id == ColorControl::Id &&
               attribute_id == ColorControl::Attributes::ColorTemperatureMireds::Id) {
        if (l->on) {
            args16(mireds_to_rx(val->val.u16), a);
            rx_ble_send(l->dev_id, RX_KEY_CCT, a);
        }
    }
    return ESP_OK;
}

static esp_err_t app_identification_cb(identification::callback_type_t type, uint16_t endpoint_id,
                                       uint8_t effect_id, uint8_t effect_variant, void *priv_data)
{
    ESP_LOGI(TAG, "identify endpoint %u", endpoint_id);
    return ESP_OK;
}

// ------------------------------------------------------------ phone app -> Matter
typedef struct {
    uint16_t ep;
    uint32_t cluster, attr;
    esp_matter_attr_val_t val;
} pending_update_t;

static void do_update(intptr_t arg)   // runs on the Matter thread
{
    pending_update_t *u = (pending_update_t *)arg;
    s_from_remote = true;             // don't echo it back over BLE
    attribute::update(u->ep, u->cluster, u->attr, &u->val);
    s_from_remote = false;
    delete u;
}

static void schedule_update(uint16_t ep, uint32_t cluster, uint32_t attr, esp_matter_attr_val_t v)
{
    pending_update_t *u = new pending_update_t{ep, cluster, attr, v};
    CHIP_ERROR err = PlatformMgr().ScheduleWork(do_update, (intptr_t)u);
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "could not schedule the update: %" CHIP_ERROR_FORMAT, err.Format());
        delete u;
    }
}

static void on_heard(const uint8_t addr[4], uint8_t dev_id, uint8_t key, const uint8_t args[3])
{
    uint16_t v = (args[1] << 8) | args[2];
    bool switched = false;
    for (int i = 0; i < N_LIGHTS; i++) {
        light_t *l = &s_lights[i];
        if (!l->follow_set || memcmp(addr, l->follow_addr, 4) != 0) continue;
        if (dev_id != l->follow_dev && dev_id != RX_DEV_ALL) continue;
        switch (key) {
        case RX_KEY_ON:
        case RX_KEY_OFF:
            l->on = key == RX_KEY_ON;
            switched = true;
            schedule_update(l->endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id,
                            esp_matter_bool(l->on));
            break;
        case RX_KEY_BRIGHTNESS:
            schedule_update(l->endpoint_id, LevelControl::Id,
                            LevelControl::Attributes::CurrentLevel::Id,
                            esp_matter_nullable_uint8(rx_to_level(v)));
            break;
#if CONFIG_RX_ENABLE_CCT
        case RX_KEY_CCT:
            schedule_update(l->endpoint_id, ColorControl::Id,
                            ColorControl::Attributes::ColorTemperatureMireds::Id,
                            esp_matter_uint16(rx_to_mireds(v)));
            break;
#endif
        default:
            break;
        }
    }
    if (switched) rx_led_signal(RX_LED_COMMAND);   // once, even for "all lamps"
}

// ------------------------------------------------------------ Matter events
static void update_led_status(void)   // on the Matter thread, or with the stack locked
{
    rx_led_set_online(s_commissioned && chip::DeviceLayer::ConnectivityMgr().IsWiFiStationConnected());
}

static void app_event_cb(const chip::DeviceLayer::ChipDeviceEvent *event, intptr_t arg)
{
    switch (event->Type) {
    case chip::DeviceLayer::DeviceEventType::kCommissioningComplete:
        ESP_LOGI(TAG, "commissioning complete, starting BLE listening");
        s_commissioned = true;
        update_led_status();
        rx_ble_set_scanning(true);
        break;
    case chip::DeviceLayer::DeviceEventType::kFabricRemoved:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) s_commissioned = false;
        update_led_status();
        break;
    case chip::DeviceLayer::DeviceEventType::kWiFiConnectivityChange:
        update_led_status();
        break;
    case chip::DeviceLayer::DeviceEventType::kBLEDeinitialized:
        ESP_LOGE(TAG, "BLE was shut down: set CONFIG_USE_BLE_ONLY_FOR_COMMISSIONING=n");
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------ console: "rx ..."
static int cmd_rx(int argc, char **argv)
{
    uint8_t a[3] = {0, 0, 0};
    auto idx = [&](int pos) -> int {
        int i = argc > pos ? atoi(argv[pos]) : 0;
        return (i >= 0 && i < N_LIGHTS) ? i : -1;
    };
    if (argc < 2 || !strcmp(argv[1], "info")) {
        printf("our remote address: %02x%02x%02x%02x\n", s_addr[0], s_addr[1], s_addr[2], s_addr[3]);
        for (int i = 0; i < N_LIGHTS; i++) {
            light_t *l = &s_lights[i];
            printf("light %d: endpoint %u, dev_id %u, follow %s", i, l->endpoint_id, l->dev_id,
                   l->follow_set ? "" : "(none)\n");
            if (l->follow_set)
                printf("%02x%02x%02x%02x dev_id %u\n", l->follow_addr[0], l->follow_addr[1],
                       l->follow_addr[2], l->follow_addr[3], l->follow_dev);
        }
        printf("commands: info | pair <i> [type] | unpair <i> | on|off <i> | bri <i> <0-1000>\n"
               "          cct <i> <0-1000> | sniff on|off | follow <i> <addr8hex> <dev_id>\n"
               "          follow <i> clear | newaddr | codes\n");
        return 0;
    }
    const char *c = argv[1];
    if (!strcmp(c, "codes")) {
        print_setup_codes();
        return 0;
    }
    if (!strcmp(c, "sniff")) {
        rx_ble_set_sniff(argc > 2 && !strcmp(argv[2], "on"));
        return 0;
    }
    if (!strcmp(c, "newaddr")) {
        esp_fill_random(s_addr, 4);
        nvs_save_addr();
        rx_ble_set_addr(s_addr);
        printf("new address %02x%02x%02x%02x; lamps must be paired again\n", s_addr[0], s_addr[1],
               s_addr[2], s_addr[3]);
        return 0;
    }
    int i = idx(2);
    if (i < 0) {
        printf("bad light index\n");
        return 1;
    }
    light_t *l = &s_lights[i];
    if (!strcmp(c, "pair")) {
        int type = argc > 3 ? atoi(argv[3]) : 0;
        a[0] = 0xAA; a[1] = type == 5 ? 0xEE : 0x66; a[2] = 0x55;
        rx_led_signal(RX_LED_PAIR);
        rx_ble_send_raw(l->dev_id, RX_KEY_PAIR, a);
    } else if (!strcmp(c, "unpair")) {
        rx_led_signal(RX_LED_COMMAND);
        rx_ble_send_raw(l->dev_id, RX_KEY_UNPAIR, a);
    } else if (!strcmp(c, "on") || !strcmp(c, "off")) {
        rx_led_signal(RX_LED_COMMAND);
        rx_ble_send_raw(l->dev_id, c[1] == 'n' ? RX_KEY_ON : RX_KEY_OFF, a);
    } else if ((!strcmp(c, "bri") || !strcmp(c, "cct")) && argc > 3) {
        args16((uint16_t)atoi(argv[3]), a);
        rx_led_signal(RX_LED_COMMAND);
        rx_ble_send_raw(l->dev_id, c[0] == 'b' ? RX_KEY_BRIGHTNESS : RX_KEY_CCT, a);
        if (c[0] == 'b') l->lamp_level = 0;   // no longer what Matter thinks it is
    } else if (!strcmp(c, "follow") && argc > 3) {
        if (!strcmp(argv[3], "clear")) {
            l->follow_set = false;
        } else if (strlen(argv[3]) == 8 && argc > 4) {
            for (int k = 0; k < 4; k++) {
                char h[3] = {argv[3][2 * k], argv[3][2 * k + 1], 0};
                l->follow_addr[k] = (uint8_t)strtoul(h, nullptr, 16);
            }
            l->follow_dev = (uint8_t)atoi(argv[4]);
            l->follow_set = true;
        } else {
            printf("usage: rx follow <i> <addr8hex> <dev_id>\n");
            return 1;
        }
        nvs_save_follow(i);
    } else {
        printf("unknown command, try: rx info\n");
        return 1;
    }
    return 0;
}

[[maybe_unused]] static void register_console(void)
{
    esp_console_cmd_t cmd = {};
    cmd.command = "rx";
    cmd.help = "BLE lamp bridge: rx info | codes | pair | on | off | bri | cct | sniff | follow";
    cmd.func = &cmd_rx;
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}

#if CONFIG_ENABLE_CHIP_SHELL
// On a USB charger (no computer) the USB console's read() fails at once instead of waiting, and
// the shell task retries without a pause. At priority 5 that starves app_main, Matter, the
// button and the LED on a single-core chip. So wait here until there is input.
static ssize_t console_read(int fd, void *buf, size_t len)
{
    ssize_t n;
    while ((n = read(fd, buf, len)) < 0) vTaskDelay(pdMS_TO_TICKS(100));
    return n;
}

static void start_console(void)
{
    // init() starts the shell task and also resets the read function, so ours can only be set
    // afterwards. Stay above the shell task until then, or it would never let us get there.
    UBaseType_t prio = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, 6);
    esp_matter::console::init();
    linenoiseSetReadFunction(console_read);
    vTaskPrioritySet(nullptr, prio);
    register_console();
}
#endif

// ------------------------------------------------------------ switching lamp 0 locally
// Changes the Matter attribute; app_attribute_update_cb() then sends it to the lamp, so
// Google Home stays in sync. Also works without Wi-Fi.
static void do_toggle(intptr_t arg)   // runs on the Matter thread
{
    light_t *l = (light_t *)arg;
    esp_matter_attr_val_t v = esp_matter_invalid(nullptr);
    if (attribute::get_val(l->endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &v) != ESP_OK) {
        ESP_LOGE(TAG, "toggle: could not read the on/off state");
        return;
    }
    v.val.b = !v.val.b;
    ESP_LOGI(TAG, "toggle: light %d %s", (int)(l - s_lights), v.val.b ? "on" : "off");
    attribute::update(l->endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &v);
}

// from any task; source is only for the log
[[maybe_unused]] static void toggle_lamp0(const char *source)
{
    ESP_LOGI(TAG, "%s: toggling light 0", source);
    CHIP_ERROR err = PlatformMgr().ScheduleWork(do_toggle, (intptr_t)&s_lights[0]);
    if (err != CHIP_NO_ERROR) ESP_LOGE(TAG, "could not schedule the toggle: %" CHIP_ERROR_FORMAT, err.Format());
}

#define INPUT_POLL_MS 10

// ------------------------------------------------------------ optional button: short = on/off, long = pair
#if CONFIG_RX_PAIR_BUTTON_GPIO >= 0
static void button_task(void *arg)
{
    const gpio_num_t pin = (gpio_num_t)CONFIG_RX_PAIR_BUTTON_GPIO;
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << pin;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&io);
    rx_button_t b = {};
    for (;;) {
        switch (rx_button_step(&b, gpio_get_level(pin) == 0, INPUT_POLL_MS)) {
        case RX_BUTTON_SHORT:
            toggle_lamp0("button");
            break;
        case RX_BUTTON_LONG: {   // repeats while held, so the lamp can be powered on meanwhile
            uint8_t a[3] = {0xAA, 0x66, 0x55};
            ESP_LOGI(TAG, "button: pairing light 0");
            rx_led_signal(RX_LED_PAIR);
            rx_ble_send_raw(s_lights[0].dev_id, RX_KEY_PAIR, a);
            break;
        }
        default:
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(INPUT_POLL_MS));
    }
}
#endif

// ------------------------------------------------------------ optional wave / cover sensor
#if CONFIG_RX_WAVE_GPIO >= 0
#if CONFIG_RX_WAVE_ACTIVE_LOW
#define WAVE_COVERED_LEVEL 0
#else
#define WAVE_COVERED_LEVEL 1
#endif

static void wave_task(void *arg)
{
    const gpio_num_t pin = (gpio_num_t)CONFIG_RX_WAVE_GPIO;
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << pin;
    io.mode = GPIO_MODE_INPUT;
    // pull to the idle level, so an unconnected pin never triggers
    if (WAVE_COVERED_LEVEL == 0) io.pull_up_en = GPIO_PULLUP_ENABLE;
    else io.pull_down_en = GPIO_PULLDOWN_ENABLE;
    gpio_config(&io);
    rx_wave_t w = {};
    for (;;) {
        if (rx_wave_step(&w, gpio_get_level(pin) == WAVE_COVERED_LEVEL, INPUT_POLL_MS))
            toggle_lamp0("wave");
        vTaskDelay(pdMS_TO_TICKS(INPUT_POLL_MS));
    }
}
#endif

// ------------------------------------------------------------ main
extern "C" void app_main()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    nvs_load();

    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    if (!node) {
        ESP_LOGE(TAG, "failed to create Matter node");
        abort();
    }

    for (int i = 0; i < N_LIGHTS; i++) {
        endpoint_t *ep;
#if CONFIG_RX_ENABLE_CCT
        color_temperature_light::config_t cfg;
        cfg.on_off.on_off = false;
        cfg.on_off_lighting.start_up_on_off = nullptr;   // keep last state after reboot
        cfg.level_control.current_level = 254;
        cfg.level_control.on_level = nullptr;   // "on" restores the previous brightness
        cfg.level_control_lighting.start_up_current_level = nullptr;
        cfg.color_control.color_mode = (uint8_t)ColorControl::ColorMode::kColorTemperature;
        cfg.color_control.enhanced_color_mode = (uint8_t)ColorControl::ColorMode::kColorTemperature;
        cfg.color_control_color_temperature.color_temperature_mireds = 250;
        cfg.color_control_color_temperature.color_temp_physical_min_mireds = MIREDS_COOL;
        cfg.color_control_color_temperature.color_temp_physical_max_mireds = MIREDS_WARM;
        cfg.color_control_color_temperature.couple_color_temp_to_level_min_mireds = MIREDS_COOL;
        cfg.color_control_color_temperature.start_up_color_temperature_mireds = nullptr;
        ep = color_temperature_light::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
#else
        dimmable_light::config_t cfg;
        cfg.on_off.on_off = false;
        cfg.on_off_lighting.start_up_on_off = nullptr;
        cfg.level_control.current_level = 254;
        cfg.level_control.on_level = nullptr;   // "on" restores the previous brightness
        cfg.level_control_lighting.start_up_current_level = nullptr;
        ep = dimmable_light::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
#endif
        if (!ep) {
            ESP_LOGE(TAG, "failed to create endpoint %d", i);
            abort();
        }
        s_lights[i].endpoint_id = endpoint::get_id(ep);
        s_lights[i].dev_id = (uint8_t)(CONFIG_RX_FIRST_DEV_ID + i);
        ESP_LOGI(TAG, "light %d -> Matter endpoint %u, rx dev_id %u", i, s_lights[i].endpoint_id,
                 s_lights[i].dev_id);
    }

#if CONFIG_CUSTOM_COMMISSIONABLE_DATA_PROVIDER
    setup_commissionable_data();
#endif
    err = esp_matter::start(app_event_cb);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_matter::start failed: %d", err);
        abort();
    }

    rx_ble_init(s_addr, on_heard);

    PlatformMgr().LockChipStack();
    bool commissioned = chip::Server::GetInstance().GetFabricTable().FabricCount() > 0;
    if (commissioned) s_commissioned = true;
    update_led_status();
    PlatformMgr().UnlockChipStack();
    if (commissioned) rx_ble_set_scanning(true);
    else print_setup_codes();   // only useful before it is added to Google Home; 'rx codes' any time

#if CONFIG_ENABLE_CHIP_SHELL
    esp_matter::console::diagnostics_register_commands();
    esp_matter::console::wifi_register_commands();
    esp_matter::console::factoryreset_register_commands();
    esp_matter::console::attribute_register_commands();
    start_console();
#else
    ESP_LOGW(TAG, "CONFIG_ENABLE_CHIP_SHELL is off: no console, 'rx' commands unavailable");
#endif

    rx_led_init();
#if CONFIG_RX_PAIR_BUTTON_GPIO >= 0
    xTaskCreate(button_task, "rx_btn", 3072, nullptr, 4, nullptr);
#endif
#if CONFIG_RX_WAVE_GPIO >= 0
    xTaskCreate(wave_task, "rx_wave", 3072, nullptr, 4, nullptr);
#endif
    ESP_LOGI(TAG, "remote address %02x%02x%02x%02x, type 'rx info' in the console", s_addr[0],
             s_addr[1], s_addr[2], s_addr[3]);
}
