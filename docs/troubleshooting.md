# 疑難排解

## 建置

| 症狀 | 可能原因與處理 |
|---|---|
| 容器裡 `bash rx-lamp-bridge/firmware/make_project.sh` 找不到檔案 | 容器啟動後停在 `/opt/espressif/esp-matter`，先 `cd /work` |
| 容器裡找不到 `/dev/ttyACM0` | `docker run` 時板子還沒插上，或序列埠名稱不同；插好後重開容器 |
| `./install.sh` 編譯 pandas 失敗、`Python.h: No such file or directory` | 系統 Python 太新（3.13／3.14），改用 Docker |
| `gn command was not found` | esp-matter 的 `install.sh` 沒跑完，或這個終端機沒有 `source …/esp-matter/export.sh` |
| 編譯錯誤在 `color_temperature` 那幾行 | esp-matter 的版本不同，欄位名稱可能不一樣。改用 release/v1.6.1，或先在 menuconfig 關掉色溫 |
| `ignoring returned value of type 'CHIP_ERROR'` | build 資料夾裡的 `main/` 是舊版程式。`git pull` 後重新複製 `firmware/main/*`，見 [build-firmware.md](build-firmware.md#只改了-firmwaremain) |
| menuconfig 的 RX lamp bridge 沒有 Setup passcode | build 資料夾裡的 `main/Kconfig.projbuild` 是舊版，或 `CONFIG_CUSTOM_COMMISSIONABLE_DATA_PROVIDER` 沒開。最簡單是刪掉 build 資料夾重新產生；或到 **Component config → ESP Matter → Commissionable Data Provider options** 選 **Commissionable Data - Custom** |
| 主機刪不掉 build 資料夾 | 檔案是容器用 root 建的，用 `sudo rm -rf` |
| `Permission denied: '/dev/ttyACM0'`（原生安裝） | `sudo usermod -aG dialout $USER`，登出再登入 |
| WSL 裡看不到開發板 | 每次插上板子都要重新 `usbipd attach --wsl --busid …` |
| 看得到 log，但打字沒反應（ESP32-C6-Zero） | `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG` 沒開，通常是沿用舊的 build 資料夾；照 [wave-sensor.md](wave-sensor.md#從-esp32-c5-換過來) 重建 |
| 接電腦正常，接 USB 充電器就完全沒反應（ESP32-C6-Zero） | 2026-12-25 以前的韌體，沒接電腦時序列埠指令列會占滿 CPU。`git pull` 後更新韌體，見 [build-firmware.md](build-firmware.md#只改了-firmwaremain) |

## Matter／Google Home

| 症狀 | 可能原因與處理 |
|---|---|
| log 沒印出 QR code | 已經加入過 Google Home 就不會自動印，打 `rx codes` |
| Google Home 找不到輸入配對碼的地方 | 在掃 QR code 的相機畫面下方，「不使用 QR 圖碼進行設定」 |
| Google Home 說找不到裝置／無法加入 | Developer Console 的 VID/PID 和 log 不一致、帳號不同，或手機沒開藍牙 |
| 加入時驗證憑證失敗 | VID/PID 被改掉了；測試憑證只對 0xFFF1／0x8000 有效 |
| 加入後 Nest Audio 控制不到 | ESP32 和 Nest Audio 不在同一個網段，或網路開了用戶端隔離 |
| 連錯 Wi-Fi | Google Home 移除裝置 → `matter esp factoryreset` → 手機切到正確 Wi-Fi → 重新加入 |
| `could not build the SPAKE2+ verifier` 後重開 | 很少見；確認密碼在 1～99999998 之間，重新 build |

## BLE／燈

| 症狀 | 可能原因與處理 |
|---|---|
| `adv start failed rc=…` | 廣播間隔不被接受：menuconfig 把 Advertising interval 改成 100 |
| `BLE busy with Matter commissioning` | 配網視窗還開著，配網完成後再試 |
| `BLE was shut down` | `CONFIG_USE_BLE_ONLY_FOR_COMMISSIONING` 沒有關掉；刪掉 `sdkconfig` 重新 build |
| `rx pair` 燈沒反應 | 上電後送得太晚；或燈要的是 `rx pair 0 5`；也可以先用手機 App 確認燈還能正常配對 |
| `erase-flash` 後燈不聽 ESP32 的 | erase-flash 會清掉遙控器位址，燈要重新 `rx pair`。之後重設請用 `matter esp factoryreset` |
| LED 一直閃紅光 | 沒連上 Wi-Fi 或還沒加入 Google Home；連上後會亮綠光 5 秒 |
| LED 紅綠顛倒 | menuconfig 切換「WS2812 LED takes red first…」 |
| 揮手沒反應 | LED 有沒有閃白光（或 log 有沒有 `wave: toggling light 0`）：沒有就用杜邦線把 GPIO 2 碰一下 GND，有反應代表是感測器的接線或距離；有閃但燈不動，代表燈還沒配對，或 Google Home 的配網視窗還開著 |
| 揮手第一次沒反應、第二次才有 | 燈的實際狀態和記錄的不同，例如剛用手機 App 操作過，或被牆壁開關斷電過 |
| 用 Google 開燈一直停在最暗 | Matter 記住的亮度是 1（例如從舊版韌體更新、沒有 erase-flash）。說一次「亮度調到 100%」 |
| Google 說「調暖一點」燈反而變冷 | menuconfig 關掉「Colour temperature value 0 means warm」 |
| Python 工具 `status 0x0C (Command Disallowed)` | BlueZ 正在用 extended advertising，改用 `--backend btmgmt` 或專用的 USB 藍牙接收器 |
