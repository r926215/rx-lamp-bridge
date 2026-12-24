# rx-lamp-bridge

讓 **Nest Audio／Google Home** 透過 **Matter** 聲控一款只認手機 App BLE 廣播的吸頂燈，不需要 Home Assistant，也不需要廠商雲端。

```mermaid
flowchart LR
    NA["Nest Audio<br/>(Matter 控制器)"] -- "Matter over Wi-Fi" --> ESP["ESP32-C6 橋接器"]
    ESP -- "BLE 廣播" --> LAMP["BLE 燈"]
    APP["手機 App"] -- "BLE 廣播" --> LAMP
    APP -. "被動監聽，同步狀態" .-> ESP
```

```
「Hey Google，開客廳燈」
Nest Audio ──Matter/Wi-Fi──▶ ESP32 ──BLE 廣播──▶ 燈
手機 App ─────────BLE 廣播────────────────▶ 燈（ESP32 也在旁邊聽，更新 Google Home 的狀態）
```

這款燈由 Android App `rx_lightcontrol`（`com.deep.smartmeicontrol`）控制。App 不走 Wi-Fi 或雲端，而是發一段混淆過的 BLE 廣播。本專案把這套協定逆向出來，再讓一顆 ESP32 同時扮演：

- 對 Google 來說，一盞 **Matter Wi-Fi 燈**
- 對真正的燈來說，一支**新的 BLE 遙控器**

## 功能

- 開關、亮度、色溫，可以用 Google Home App 或 Nest Audio 語音控制
- 開關燈和手機 App 一樣只送一個指令，開燈時回到關燈前的亮度
- 一顆 ESP32 可以控制最多 8 盞燈，每盞是一個 Matter 端點
- 監聽手機 App 的操作，讓 Google Home 上的狀態跟著更新
- 序列埠 `rx` 指令：配對、測試、監聽、印出配對碼
- 揮手或遮擋感測器開關燈，取代牆壁開關（選配，見 [docs/wave-sensor.md](docs/wave-sensor.md)）
- 可在 menuconfig 自訂 Matter 配對密碼、選配一顆實體按鈕（短按開關燈、長按配對）和 LED 狀態燈
- 協定的 Python 參考實作與 Linux 工具（監聽、解碼、命令列、MQTT＋Home Assistant 橋接）

## 目錄

```
rx-lamp-bridge/
├── README.md
├── docs/
│   ├── protocol.md          BLE 協定逆向分析（封包格式、混淆、指令、驗證）
│   ├── architecture.md      架構、資料流、數值對應
│   ├── build-firmware.md    建置環境、編譯、燒錄、menuconfig
│   ├── wave-sensor.md       揮手感測器接線、從 C5 換成 C6-Zero
│   ├── google-home.md       加入 Google Home、燈的配對、rx 指令、重設
│   ├── python-tools.md      Python 工具與 MQTT 橋接
│   └── troubleshooting.md   疑難排解
├── firmware/                ESP-IDF＋esp-matter 韌體（ESP32-C5／C6）
│   ├── main/                app_main.cpp、rx_ble.c/.h、rx_protocol.c/.h、rx_wave.c/.h、rx_button.c/.h、rx_led.c/.h、Kconfig
│   ├── make_project.sh      從 esp-matter 的 light 範例產生可編譯的專案
│   ├── sdkconfig.rx.defaults（.esp32c6 是 C6 專用設定）
│   └── test/                在電腦上比對 C 版和 Python 版
├── python/                  Python 參考實作（rxlight）與 Docker 部署
│   ├── rxlight/
│   ├── tools/verify_against_native.py
│   ├── Dockerfile
│   └── docker-compose.yml
└── .github/workflows/protocol-test.yml
```

## 快速開始

版本：**ESP-IDF v6.0.2**、**esp-matter release/v1.6.1**。

需要：ESP32-C6 開發板（微雪 ESP32-C6-Zero；ESP32-C5 也可以，指令裡的 `esp32c6` 改成 `esp32c5`）、裝了 Docker 的 Linux 電腦、Google Home App＋Nest Audio。詳細步驟見 [docs/build-firmware.md](docs/build-firmware.md) 與 [docs/google-home.md](docs/google-home.md)。

```bash
# 主機
docker pull espressif/esp-matter:release-v1.6.1_idf_v6.0.2
mkdir -p ~/esp-work && git clone <這個 repo 的網址> ~/esp-work/rx-lamp-bridge
docker run --rm -it -v ~/esp-work:/work -w /work --device=/dev/ttyACM0 \
    espressif/esp-matter:release-v1.6.1_idf_v6.0.2

# 容器裡（容器會停在 /opt/espressif/esp-matter，先切回 /work）
cd /work
bash rx-lamp-bridge/firmware/make_project.sh /work/rx-matter-build
cd rx-matter-build
idf.py set-target esp32c6
idf.py menuconfig        # RX lamp bridge：燈的數量、配對密碼、按鈕 GPIO…
idf.py build
idf.py -p /dev/ttyACM0 erase-flash flash monitor
```

接著：

1. 在 Google Home Developer Console 建一個 Matter 測試整合（VID `0xFFF1`、PID `0x8000`）。
2. Google Home App → 新增 → Matter 裝置，掃 log 裡的 QR code 或輸入手動配對碼（`rx codes` 可再印一次）。
3. 燈斷電再上電，幾秒內在序列埠打 `rx pair 0`。
4. 「Hey Google，開燈」。

ESP32 和 Nest Audio 要在同一個 Wi-Fi，且不能開用戶端隔離。

## 更新韌體（保留配對）

`erase-flash` 只有第一次燒錄要用。之後改了程式，在容器裡沿用原本的 build 資料夾：

```bash
cd /work
cp rx-lamp-bridge/firmware/main/* rx-matter-build/main/
cd rx-matter-build
idf.py build
idf.py -p /dev/ttyACM0 flash monitor     # 不要加 erase-flash
```

這樣 Google Home 和燈都不用重新配對，配對碼也不變。**不要**執行 `erase-flash`（會清掉所有配對）或 `set-target`（會把 menuconfig 的設定還原成預設值，包括配對密碼）。

改了 `sdkconfig.rx.defaults` 或需要重建 build 資料夾時，見 [docs/build-firmware.md](docs/build-firmware.md#更新韌體保留配對)。

## 驗證狀態

| 項目 | 狀態 |
|---|---|
| Python 編碼器 vs. APK 原生碼（Unicorn 模擬） | 3001／3001 組逐位元組一致 |
| 真實空中封包（社群公開的同系 App 錄製） | 能正確解碼 |
| C 版 vs. Python 版（編碼＋解碼） | 5000／5000 組一致，CI 每次 push 都會跑 |
| ESP32-C6，ESP-IDF v6.0.2＋esp-matter v1.6.1 | 編譯、燒錄成功，實機可以控制燈（2026-12-25） |
| ESP32-C6 接 USB 充電器獨立運作（不接電腦） | 實機確認正常（2026-12-25） |
| ESP32-C5 | 確認可用（2026-12-18 以 ESP-IDF v5.5.5＋esp-matter v1.5 首次實測，語音開關燈正常） |
| BOOT 鍵短按／長按、LED 燈號 | 實機確認正常 |
| 色溫方向、亮度範圍 | 實機確認正常，預設值（0 是暖光）正確 |
| 手機 App 和 ESP32 同時配對 | 實機確認兩邊都能控制 |
| **揮手感測器** | **實機未確認**；判斷邏輯有電腦測試（CI 會跑） |
| CI | 只測協定、揮手和按鈕的邏輯，不會編譯韌體 |

## 已知限制

- 燈不回報狀態。用牆壁開關斷電，或用沒有 `rx follow` 的遙控器操作時，Google Home 上的狀態會不準。
- 協定沒有真正的加密，滾碼只有 8 bit，藍牙範圍內的人都能重放封包（見 [docs/protocol.md](docs/protocol.md#10-安全性附註)）。
- 使用的是 Matter 測試 VID/PID 與測試憑證，只適合自用，不能當成認證產品。

## 免責聲明

本專案是為了讓自己購買的設備能互通而做的研究，與 App 開發商、燈具製造商、Google 或 Connectivity Standards Alliance 沒有任何關係，也沒有得到他們的授權或背書。文中提到的名稱與商標屬於各自的擁有者。repo 裡不包含 APK 或其中的程式碼；協定說明中的兩組常數表是互通所必需的資料。使用風險自負。

## 授權

尚未選定授權條款。在加入 `LICENSE` 檔之前，依著作權法預設保留所有權利。
