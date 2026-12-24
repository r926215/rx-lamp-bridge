# 架構

## 整體

```mermaid
flowchart LR
    NA["Nest Audio<br/>(Matter 控制器)"] -- "Matter over Wi-Fi" --> ESP["ESP32 橋接器<br/>firmware/"]
    ESP -- "BLE 廣播<br/>(rx 協定)" --> LAMP["BLE 燈"]
    APP["手機 App<br/>rx_lightcontrol"] -- "BLE 廣播" --> LAMP
    APP -. "ESP32 被動監聽<br/>同步狀態" .-> ESP
```

ESP32 一台身兼兩職：

1. **對 Google 來說，它是一盞 Matter 燈**（Wi-Fi）。Nest Audio 是 Matter 控制器，說「開燈」時它會改這盞燈的 OnOff 屬性。
2. **對真正的燈來說，它是一支新的遙控器**。屬性一改，ESP32 就用 BLE 送出和手機 App 同格式的廣播封包（見 [protocol.md](protocol.md)）。

燈不會回報狀態，所以 ESP32 也會被動掃描。聽到手機 App 開關燈時，它把同一個變化寫回 Matter，Google Home 上的狀態就跟著變。用牆壁開關直接斷電的情況偵測不到。

Nest Audio 不是 Thread border router，所以只能走 **Matter over Wi-Fi**。

## 為什麼 ESP32 用自己的遙控器位址

App 的滾碼（pid）存在手機上。如果 ESP32 共用手機的位址，兩邊的滾碼不同步，燈會不會兩邊都接受並不確定。所以 ESP32 第一次開機時隨機產生自己的 4 byte 位址，存在 NVS（`rxlight` 命名空間），再用配對指令讓燈記住它。手機 App 照常可以用。

## 韌體裡的資料流

```
Google 說「開燈」
  → Matter 改 OnOff 屬性
  → app_attribute_update_cb()（PRE_UPDATE）
  → rx_ble_send(dev_id, B3, …)
  → rx_encode() 產生 mode 0／mode 1 兩個封包
  → NimBLE legacy advertising，照 App 的節奏重送 5 次
  → 燈

揮手或短按按鈕（選配）
  → wave_task()／button_task() 每 10 ms 取樣 → rx_wave_step()／rx_button_step() 判斷
  → toggle_lamp0()
  → do_toggle() 在 Matter 執行緒把 OnOff 反過來
  → 之後和 Google 說「開燈」一樣，Google Home 的狀態也跟著變

手機 App 按「關」
  → 燈收到（同時 ESP32 也收到）
  → handle_adv() → rx_extract() → rx_decode()
  → on_heard()：位址和 dev_id 符合 `rx follow` 設定的才處理
  → PlatformMgr().ScheduleWork() 回到 Matter 執行緒
  → attribute::update()（s_from_remote = true，避免又送回燈）
  → Google Home 顯示關
```

## 數值對應

| Matter 屬性 | 範圍 | 燈的指令 | 範圍 |
|---|---|---|---|
| OnOff | true／false | `B3`／`B2` | |
| CurrentLevel | 1..254 | `B5` | 1..1000（線性換算） |
| ColorTemperatureMireds | 154..370（6500 K..2700 K） | `B7` | 0..1000（對 kelvin 線性，方向可在 menuconfig 反轉） |

燈關著的時候，Matter 改亮度或色溫不會送出指令，免得把燈打開。

每盞燈是一個 Matter 端點（預設 `color_temperature_light`，關掉色溫時是 `dimmable_light`），dev_id 從 menuconfig 的「dev_id of the first lamp」開始遞增。

## 開關燈時的亮度變化

Matter SDK 收到 Off 時，會先把 CurrentLevel 降到 1 再把 OnOff 改成 false；收到 On 時，會先設成 1 再跳到目標亮度。這些中間值如果照樣送出去，燈會先變暗才關，而且會記住最暗的亮度，下次開燈就先暗再亮。

所以 `app_main.cpp` 在亮度改變後等 50 ms 才處理（`level_settled()`）：燈已經關了就不送，亮度和燈上次收到的一樣也不送。`on_level` 設為 null，開燈時回到關燈前的亮度。

## 指令合併

Google 調亮度時常常在短時間內連續改很多次。`rx_ble.c` 對開關、亮度、色溫各保留一個「最新值」欄位，只送最後一次，不會把空中塞滿過時的指令。配對、解除配對和序列埠測試指令（`rx_ble_send_raw()`）不合併。

Matter 配網期間藍牙被 Matter 佔用，這時的指令會被略過並印出警告。

## 檔案

| 檔案 | 內容 |
|---|---|
| `firmware/main/rx_protocol.c/.h` | 協定本體：`rx_encode()`（`DELI_Pack_Encode()` 的 C 版）、`rx_decode()`、`rx_extract()` |
| `firmware/main/rx_ble.c/.h` | NimBLE 廣播發送、被動掃描、去重與指令合併 |
| `firmware/main/rx_wave.c/.h` | 揮手／遮擋的判斷，不依賴 ESP-IDF |
| `firmware/main/rx_button.c/.h` | 短按／長按的判斷，不依賴 ESP-IDF |
| `firmware/main/rx_led.c/.h` | WS2812 LED 狀態燈（RMT）：連線狀態是背景，操作時短暫插播 |
| `firmware/main/app_main.cpp` | Matter 端點、屬性回呼、狀態同步、`rx` 序列埠指令、自訂配對碼、按鈕與揮手感測器 |
| `firmware/main/Kconfig.projbuild` | menuconfig 的「RX lamp bridge」選單 |
| `firmware/sdkconfig.rx.defaults` | 附加到 esp-matter 範例設定的選項 |
| `firmware/sdkconfig.rx.defaults.esp32c6` | 只用在 ESP32-C6 的選項 |
| `firmware/make_project.sh` | 從 esp-matter 的 `examples/light` 產生可編譯的專案 |
| `firmware/test/` | 在電腦上比對 C 版和 Python 版 |
| `python/rxlight/` | Python 參考實作與 Linux 主機用的工具（見 [python-tools.md](python-tools.md)） |
