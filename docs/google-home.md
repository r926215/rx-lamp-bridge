# 加入 Google Home 與燈的配對

前提：韌體已經燒好，序列埠 monitor 開著（見 [build-firmware.md](build-firmware.md)）。

## 1. 網路需求

- ESP32 和 Nest Audio 要在**同一個網段**（同一個 SSID），而且這個網路**不能開用戶端隔離（client isolation／AP isolation）**，否則 Nest Audio 找不到 ESP32。
- 加入時手機要開藍牙，並連在你要給 ESP32 用的那個 Wi-Fi。Google Home 會把手機當下連的網路帳密送給 ESP32。

## 2. 建立 Google Home Developer Console 測試整合（只做一次）

自己做的 Matter 裝置沒有經過認證，Google Home 要先知道你的測試 VID/PID 才肯加入。

1. 打開 Google Home Developer Console，用**和手機 Google Home App 同一個 Google 帳號**登入，建立一個專案。
2. 新增 **Matter integration**，裝置類型選 **Light**。
3. Vendor ID 填 **0xFFF1**，Product ID 填 **0x8000**（開機 log 的 `setup:` 那行會印出，以 log 為準）。
4. 儲存。

## 3. 加入 Google Home

1. Google Home App → 下方「裝置」→「＋ 新增」→「Matter 裝置」（有些版本叫「已啟用 Matter 的裝置」，或在「新裝置」裡面）。
2. 掃 QR code。最簡單的做法是把 log 裡的 `https://project-chip.github.io/connectedhomeip/qrcode.html?data=MT…` 網址貼到電腦瀏覽器，用手機掃螢幕上的 QR code。
3. 或者輸入手動配對碼：**這個選項藏在掃 QR code 的相機畫面裡**，畫面下方有「不使用 QR 圖碼進行設定」，點它就能輸入 11 位數的碼（預設 `34970112332`，或 `rx codes` 印出的值）。
4. 選房間、取名字，例如「客廳燈」。

成功後 log 會出現 `commissioning complete, starting BLE listening`。

找不到 Matter 選項或加入被擋：確認 Developer Console 的整合已建立、帳號相同；Android 手機請先到 Play 商店更新 Google Play 服務和 Google Home（Matter 配對由 Google Play 服務負責）。

## 4. 讓 ESP32 和燈配對

ESP32 有自己的隨機遙控器位址，手機 App 不受影響。

1. 在 monitor 打 `rx info`，確認 `our remote address` 和 `light 0 … dev_id 1`。
2. **燈斷電再上電**（牆壁開關關掉再打開）。
3. 幾秒內（越快越好）打：
   ```
   rx pair 0
   ```
   「天境燈」（燈種 5）改打 `rx pair 0 5`。有設定按鈕的話（ESP32-C6-Zero 是 BOOT 鍵），按住 3 秒也一樣；按著不放會每 1.5 秒重送，可以先按住再把燈上電（燈種 5 只能用指令）。
4. 燈通常會閃一下表示記住了。
5. 測試：`rx off 0`、`rx on 0`、`rx bri 0 300`、`rx cct 0 800`

這些 `rx` 指令直接送封包，不會更新 Google Home 上的狀態。

## 5. Hey Google，開燈

到這一步，「Hey Google，開客廳燈」「把客廳燈調到 30%」「客廳燈調暖一點」就會變成 Matter 屬性改變 → BLE 廣播 → 燈。

## 6. 讓 Google Home 跟著手機 App 的操作更新（可選）

1. 打 `rx sniff on`，然後用手機 App 開關那盞燈，會印出：
   ```
   rx heard: addr=a1b2c3d4 dev_id=1 key=0xB3 ...
   ```
   （位址是範例。）這是**手機 App** 的位址和它給這盞燈的編號，不一定等於 ESP32 用的 dev_id。
2. 告訴 ESP32 這盞燈要跟著誰：
   ```
   rx follow 0 a1b2c3d4 1
   rx sniff off
   ```
   設定存在 NVS，重開機也在。之後用 App 開關燈，Google Home 上的狀態也會跟著變。

## 7. `rx` 指令一覽

| 指令 | 作用 |
|---|---|
| `rx info` | 顯示 ESP32 的遙控器位址、每盞燈的端點、dev_id、follow 設定 |
| `rx codes` | 再印一次配對密碼、QR code、手動配對碼 |
| `rx pair <i> [type]` | 送配對指令給第 i 盞燈（type 5 = 天境燈） |
| `rx unpair <i>` | 送解除配對指令 |
| `rx on <i>`／`rx off <i>` | 開／關 |
| `rx bri <i> <0-1000>` | 亮度 |
| `rx cct <i> <0-1000>` | 色溫 |
| `rx sniff on`／`off` | 印出聽到的所有封包 |
| `rx follow <i> <addr8hex> <dev_id>` | 讓第 i 盞燈跟著某支遙控器的操作 |
| `rx follow <i> clear` | 取消 |
| `rx newaddr` | 換一個新的遙控器位址（所有燈要重新配對） |

## 8. 重設

| 做法 | 清掉什麼 | 燈要不要重新配對 |
|---|---|---|
| 序列埠打 `matter esp factoryreset` | Matter 配對資料與 Wi-Fi 帳密 | **不用**，遙控器位址存在另一個 NVS 命名空間（`rxlight`），會保留 |
| `idf.py -p /dev/ttyACM0 erase-flash flash` | 整顆 flash | **要**，開機會產生新的遙控器位址 |

連錯網路或想重新加入 Google Home：先在 Google Home App 移除裝置（點進那盞燈 → 齒輪 → 移除裝置），再 `matter esp factoryreset`，手機切到正確的 Wi-Fi，重新加入。
