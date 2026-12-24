# 編譯與燒錄韌體

## 需要的東西

| 項目 | 說明 |
|---|---|
| ESP32-C6 或 ESP32-C5 開發板 | 以下指令以微雪 ESP32-C6-Zero 為例；用 C5 時把 `esp32c6` 改成 `esp32c5`。從 C5 換到 C6 見 [wave-sensor.md](wave-sensor.md#從-esp32-c5-換過來) |
| 裝了 Docker 的 Linux 電腦（建議），或 Linux／macOS 原生環境 | 映像檔下載約 6 GB，解壓後更大，建議預留 30 GB。Windows 請看「Windows：WSL2」 |
| Google Home App＋Nest Audio | 設定步驟見 [google-home.md](google-home.md) |

版本：**ESP-IDF v6.0.2**、**esp-matter release/v1.6.1**。這是 Espressif 建議的組合，兩者要一起換，不要只升級其中一個。從 v5.5.5 升級見[下方說明](#從-esp-idf-v555esp-matter-v15-升級)。

## A. Docker（推薦，不改動系統）

Espressif 的官方映像檔剛好對應這個版本，主機只需要 Docker。新版 Linux（例如 Ubuntu 26.04，內建 Python 3.14）的原生安裝會失敗，請用這個方法。

```bash
docker pull espressif/esp-matter:release-v1.6.1_idf_v6.0.2
mkdir -p ~/esp-work
git clone <這個 repo 的網址> ~/esp-work/rx-lamp-bridge   # 或把 zip 解壓縮到這裡
```

先插上開發板，用 `ls /dev/ttyACM*` 確認序列埠名稱，再開容器：

```bash
docker run --rm -it \
    -v ~/esp-work:/work -w /work \
    --device=/dev/ttyACM0 \
    espressif/esp-matter:release-v1.6.1_idf_v6.0.2
```

容器的啟動腳本會切到 `/opt/espressif/esp-matter`，蓋掉 `-w /work`。所以**進到容器後第一件事是 `cd /work`**：

```bash
cd /work
bash rx-lamp-bridge/firmware/make_project.sh /work/rx-matter-build
cd /work/rx-matter-build
idf.py set-target esp32c6
idf.py menuconfig          # 可選，見下方「menuconfig 選項」
idf.py build
idf.py -p /dev/ttyACM0 erase-flash flash monitor
```

離開 monitor 按 `Ctrl+]`。

如果 `idf.py` 找不到，或 `$ESP_MATTER_PATH` 是空的：

```bash
source $IDF_PATH/export.sh
source $ESP_MATTER_PATH/export.sh
```

建置結果留在主機的 `~/esp-work/rx-matter-build`，下次開新容器可以接著用。這些檔案的擁有者是 root，要從主機刪除時加 `sudo`。

## B. Linux／macOS 原生安裝

只適用於系統 Python **3.12 或更舊**的電腦。

```bash
mkdir -p ~/esp && cd ~/esp

# ESP-IDF
git clone --depth 1 --branch v6.0.2 --recursive --shallow-submodules \
    https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh esp32c5,esp32c6 && cd ..
source ~/esp/esp-idf/export.sh

# esp-matter（淺層 clone，省空間）
git clone --depth 1 --branch release/v1.6.1 https://github.com/espressif/esp-matter.git
cd esp-matter
git submodule update --init --depth 1
cd connectedhomeip/connectedhomeip
./scripts/checkout_submodules.py --platform esp32 linux --shallow   # macOS 改成 darwin
cd ../..
./install.sh --no-host-tool
cd ..
```

之後每個新終端機都要先：

```bash
source ~/esp/esp-idf/export.sh
source ~/esp/esp-matter/export.sh
```

然後：

```bash
bash path/to/rx-lamp-bridge/firmware/make_project.sh ~/esp/rx-matter-build
cd ~/esp/rx-matter-build
idf.py set-target esp32c6
idf.py menuconfig
idf.py build
idf.py -p /dev/ttyACM0 erase-flash flash monitor   # macOS 通常是 /dev/cu.usbmodem*
```

安裝全部在 `~/esp` 和 `~/.espressif`，想重來就刪掉這兩個資料夾。

## C. Windows：WSL2

esp-matter 不支援直接在 Windows 上建置。

1. 系統管理員 PowerShell：`wsl --install -d Ubuntu-22.04`
2. 在 Ubuntu 裡照 **B** 安裝，**clone 在 WSL 自己的家目錄**（`~/esp`），不要放在 `/mnt/c/...`。
3. 燒錄擇一：
   - **usbipd-win 把 USB 接進 WSL**（之後和 Linux 一樣用 `/dev/ttyACM0`）：
     ```powershell
     usbipd list                      # 找到開發板的 BUSID，例如 2-3
     usbipd bind --busid 2-3          # 只做一次
     usbipd attach --wsl --busid 2-3  # 每次插上板子都要做
     ```
   - **WSL 編譯、Windows 燒錄**：Windows 裝 `pip install esptool`，在 PowerShell：
     ```powershell
     cd \\wsl$\Ubuntu-22.04\home\<使用者名稱>\esp\rx-matter-build\build
     python -m esptool --chip esp32c6 -p COM5 erase_flash
     python -m esptool --chip esp32c6 -p COM5 -b 460800 write_flash "@flash_args"
     ```
     看 log 用序列埠工具（例如 PuTTY），鮑率 115200。

## make_project.sh 做了什麼

1. 複製 esp-matter 官方的 `examples/light`（裡面已經有 Matter 需要的分割表與設定）到你指定的資料夾。
2. 把範例的 `main/` 換成本 repo 的 `firmware/main/`。
3. 把 `sdkconfig.rx.defaults` 附加到每一個 `sdkconfig.defaults*` 的最後，確保晶片專屬的設定不會蓋掉它。
4. 把 `sdkconfig.rx.defaults.<晶片>` 附加到對應的 `sdkconfig.defaults.<晶片>`。目前只有 ESP32-C6：序列埠指令改走內建 USB、BOOT 鍵（GPIO 9）短按開關燈／長按配對、揮手感測器用 GPIO 2。

目的地資料夾已經存在時會停下來，不會覆蓋。不指定目的地時，預設是 repo 根目錄下的 `rx-matter-build/`（已在 `.gitignore` 裡）。

## 更新韌體（保留配對）

要保留的資料分別存在兩個地方：

| 資料 | 存在哪裡 | 什麼動作會清掉 |
|---|---|---|
| Google Home 配對、Wi-Fi 帳密 | ESP32 的 NVS | `erase-flash`、`matter esp factoryreset` |
| 遙控器位址（燈的配對）、`rx follow` 設定 | ESP32 的 NVS | `erase-flash`；`rx newaddr` 會換掉位址 |
| 配對密碼、discriminator、燈的數量等 menuconfig 選項 | build 資料夾的 `sdkconfig` | 刪掉 build 資料夾、`idf.py set-target` |

`idf.py flash` 只寫入程式，不會動到 NVS。

### 只改了 `firmware/main/`

沿用原本的 build 資料夾，不要重跑 `make_project.sh` 或 `set-target`：

```bash
cd /work
cp rx-lamp-bridge/firmware/main/* rx-matter-build/main/
cd rx-matter-build
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

用 Windows 的 esptool 燒錄時，跳過 `erase_flash`，只執行 `write_flash` 那一行。

燒完後在序列埠確認：`rx info` 的 `our remote address` 和更新前一樣，`rx codes` 印出的配對碼也一樣。

### 改了 `sdkconfig.rx.defaults`，或要重建 build 資料夾

`sdkconfig` 已經存在時，`sdkconfig.rx.defaults` 的新設定**不會**自動套用，所以要重建。先把自己的 menuconfig 選項存出來，再帶進新的資料夾：

```bash
cd /work
grep -E '^(# )?CONFIG_RX_' rx-matter-build/sdkconfig > my-rx.defaults
mv rx-matter-build rx-matter-build.old
bash rx-lamp-bridge/firmware/make_project.sh /work/rx-matter-build
cat my-rx.defaults >> rx-matter-build/sdkconfig.defaults    # 要在 set-target 之前
cd rx-matter-build
idf.py set-target esp32c6
grep CONFIG_RX_ sdkconfig                                   # 確認密碼等設定正確
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

`my-rx.defaults` 裡有配對密碼，不要 commit。這裡只會帶走「RX lamp bridge」選單的設定；在 menuconfig 其他地方改過的選項要自己重設。確認新版正常後，再刪掉 `rx-matter-build.old`。

改了燈的數量或色溫選項時，Matter 端點會跟著變，Google Home 可能要移除裝置再重新加入；已配對的燈不受影響。

### 從 ESP-IDF v5.5.5／esp-matter v1.5 升級

1. 先照下方「備份 NVS」留一份配對資料。
2. 改用新的映像檔 `espressif/esp-matter:release-v1.6.1_idf_v6.0.2` 開容器。
3. 照上一節「重建 build 資料夾」的步驟做。v5.5.5 的 build 資料夾不能沿用。
4. 燒錄時用 `flash`，**不要加 `erase-flash`**。

兩版的 NVS 分割區位置相同，配網和燈的配對應該會保留，但這條升級路徑還沒在實機上試過。

### 備份 NVS（選用）

想在更新前留一份配對資料：

```bash
python -m esptool --chip esp32c6 -p /dev/ttyACM0 read_flash 0x10000 0xC000 nvs-backup.bin
```

不小心清掉時，可以寫回**同一塊**板子：

```bash
python -m esptool --chip esp32c6 -p /dev/ttyACM0 write_flash 0x10000 nvs-backup.bin
```

位址是 esp-matter release/v1.6.1（和 v1.5 相同）`examples/light` 的分割表（`partitions.csv` 的 `nvs`），換版本時要先核對。備份檔裡有 Wi-Fi 密碼和 Matter 金鑰，不要上傳或分享。

## sdkconfig.rx.defaults 的重點

| 設定 | 原因 |
|---|---|
| `CONFIG_ENABLE_WIFI_STATION=y`、`CONFIG_OPENTHREAD_ENABLED=n` | Nest Audio 不是 Thread border router，只能走 Wi-Fi |
| `CONFIG_USE_BLE_ONLY_FOR_COMMISSIONING=n` | 預設 Matter 配網完會關掉藍牙，但我們還要用藍牙控燈 |
| `CONFIG_BT_NIMBLE_EXT_ADV=n` | 程式用傳統（legacy）廣播 API |
| `CONFIG_ENABLE_CHIP_SHELL=y` | 開啟序列埠指令列（`matter …`、`rx …`） |
| `CONFIG_CUSTOM_COMMISSIONABLE_DATA_PROVIDER=y` | 配對密碼和 discriminator 改用 menuconfig 的值 |
| `CONFIG_DEVICE_VENDOR_ID=0xFFF1`、`CONFIG_DEVICE_PRODUCT_ID=0x8000` | 韌體內建的測試憑證（DAC）是發給這組 VID/PID 的，**不要改**，否則 Google Home 驗證裝置憑證會失敗 |
| `CONFIG_LWIP_LOCAL_HOSTNAME="lightCtrl-bridger"` | 路由器後台顯示的 DHCP 主機名稱，只能用英數字和連字號，可自行修改 |

## menuconfig 選項

`idf.py menuconfig` → **RX lamp bridge**：

| 選項 | 預設 | 意思 |
|---|---|---|
| Number of lamps | 1 | 幾盞燈；每盞在 Google Home 是一個獨立的燈 |
| dev_id of the first lamp | 1 | ESP32 這支遙控器給燈的編號（1～15） |
| Lamps have colour temperature | y | 關掉就只當可調光燈 |
| Colour temperature value 0 means warm | y | 色溫方向，實測相反就關掉 |
| Repeats / Hold ms | 5 / 120 | 每個指令重送幾次、每個封包播多久（App 是 5 / 100） |
| Advertising interval | 20 ms | 封包在空中時的廣播間隔 |
| Button GPIO | -1（C6 是 9） | 接一顆按鈕（按下接地）：短按開關第 0 盞燈，按住 3 秒配對；-1 表示不用。ESP32-C5 開發板（含微雪 ESP32-C5-WIFI6-KIT）的 BOOT 鍵是 GPIO 28；ESP32-C6-Zero 是 GPIO 9，已自動設好 |
| WS2812 LED GPIO | -1（C6 是 8） | 狀態燈，燈號見 [wave-sensor.md](wave-sensor.md#led-燈號) |
| WS2812 LED takes red first… | n（C6 是 y） | LED 色序，紅綠顛倒時改這項 |
| Keep the green LED on… | n | 連線後綠燈恆亮；預設亮 5 秒就熄 |
| Wave / cover sensor GPIO | -1（C6 是 2） | 揮手感測器的輸出腳，切換第 0 盞燈，見 [wave-sensor.md](wave-sensor.md) |
| Wave sensor output is low… | y | 感測器擋住時輸出低電位 |
| Setup passcode | 20202021 | 配對用的 8 位數密碼，QR code 和手動配對碼由它產生 |
| Setup discriminator | 3840 | 0～4095，配對時用來分辨不同裝置 |

Matter 不允許 00000000、11111111～99999999 這類重複數字，也不允許 12345678、87654321；選了的話韌體會改回 20202021 並印出錯誤。

改了密碼或 discriminator 之後要重新 build、`erase-flash` 燒錄，已加入 Google Home 的話要先移除再用新碼加入。

## 開機 log

還沒加入 Google Home 時，開機會印出配對資料（數值依你的設定）：

```
I (xxxx) rx_matter: setup: passcode 20202021, discriminator 3840, VID 0xFFF1, PID 0x8000
I (xxxx) chip[SVR]: SetupQRCode: [MT:Y.K9042C00KA0648G00]
I (xxxx) chip[SVR]: https://project-chip.github.io/connectedhomeip/qrcode.html?data=MT%3AY.K9042C00KA0648G00
I (xxxx) chip[SVR]: Manual pairing code: [34970112332]
I (xxxx) rx_matter: remote address xxxxxxxx, type 'rx info' in the console
```

上面是預設值 20202021／3840 對應的碼。之後任何時候都可以在序列埠打 `rx codes` 再印一次。

## 在電腦上測協定（不需要 ESP-IDF）

```bash
gcc -O2 -o /tmp/host_test firmware/test/host_test.c firmware/main/rx_protocol.c
python3 -I firmware/test/compare_with_python.py python /tmp/host_test
# 5000/5000 cases match (encode + decode round trip)
```

repo 裡的 CI（`.github/workflows/protocol-test.yml`）會在每次 push 時跑同一個測試，GitHub Actions 和 Gitea Actions 都能用。
