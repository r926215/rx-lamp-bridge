# rx_lightcontrol BLE 廣播協定（逆向分析）

> 本文件是為了**互通性研究**而整理，目的是讓自己買的燈能接上 Matter／Google Home。
> 本專案與 App 開發商、燈具製造商沒有任何關係，也沒有得到他們的授權或背書。
> 文中的 App 名稱、套件名稱只用來說明分析對象。

## 1. 分析對象

| 項目 | 內容 |
|---|---|
| App | `rx_lightcontrol` v2.5（2025-10-21 版），Android |
| 套件名稱 | `com.deep.smartmeicontrol`，versionCode 33 |
| APK SHA-256 | `c415153c…6cae546f`（前後各 8 碼） |
| 關鍵原生函式庫 | `lib/arm64-v8a/libmsglibrary.so`，函式 `DELI_Pack_Encode()` |
| 同系 App | ZhiMeiDengKong（智美燈控），封包特徵相同 |

## 2. 結論摘要

- 這個 App 控燈**不走 Wi-Fi、不走雲端，也不建立 BLE 連線**。手機只發出一段 **BLE 廣播（advertising）**，燈在旁邊被動掃描，收到就執行。
- 燈**不會回傳任何狀態**。
- 封包由 `DELI_Pack_Encode()` 產生：用兩組 App 內建的 16 byte 表做 XOR／加法混淆，再加 CRC-16/XMODEM。這只是**混淆**，沒有帳號、金鑰交換或每個使用者不同的密鑰。
- 「遙控器位址」是 App 第一次配對時隨機產生的 4 bytes，燈只認「位址＋燈編號」。
- App 裡另有一個舊的雲端模組，但主畫面 `SmartHomeScreen` 完全沒用到，控燈不需要任何帳號。分析過程沒有連線到廠商伺服器。

## 3. 分析方法

1. **反編譯 Java 層**（jadx）：找出 `BleManager`（`f.c.c.b.b`）的各個控制方法、`DLKeyCode`（`f.c.c.a.a`）的指令碼常數，以及 `AddDeviceFragment` 的配對流程。廣播的發送在 `f.c.c.b.a.e()`。
2. **找出原生函式**：Java 層透過 JNI 呼叫 `libmsglibrary.so` 的 `DELI_Pack_Encode(mode, addr, dev_id, pid, key, args, rnd, out)`，輸出 31 bytes 的 `Tx_Payload`。
3. **反組譯 arm64 原生碼**，把演算法改寫成 Python（[`python/rxlight/encoder.py`](../python/rxlight/encoder.py)）。兩組表在 `.rodata` 的 `0x26fc3`、`0x26fd3`。
4. **對原生碼驗證**：用 Unicorn 直接執行 APK 裡的 arm64 機器碼，和 Python 版比對 3001 組隨機輸入，**逐位元組全部一致**。腳本：[`python/tools/verify_against_native.py`](../python/tools/verify_against_native.py)（需要你自己從 APK 取出 `.so`，本 repo 不附）。
5. **對真實封包驗證**：Home Assistant 社群論壇上有人貼出同系 App 的實際空中封包，解碼器能正確解開（CRC 正確，內容是「開燈、dev_id 1」）。
6. **C 版移植**：韌體用的 [`firmware/main/rx_protocol.c`](../firmware/main/rx_protocol.c) 和 Python 版比對 5000 組隨機輸入（編碼＋解碼來回），全部一致。腳本：[`firmware/test/`](../firmware/test/)。

## 4. 傳輸層

| 項目 | 內容 |
|---|---|
| 方式 | BLE legacy advertising，`ADV_IND`（App 設為 connectable），TX power HIGH，`ADVERTISE_MODE_LOW_LATENCY` |
| 資料位置 | AD type `0x03`（Complete List of 16-bit Service UUIDs），13 個 UUID = 26 bytes |
| 一個指令 | 產生 mode 0、mode 1 兩個封包，整組重複 5 次，每個封包播 100 ms 後換下一個（共約 1 秒） |
| 空中格式 | `02 01 1A` `1B 03` + 26 bytes |

App 的小技巧：它把 26 bytes 每兩個一組，組成 `0000YYXX-0000-1000-8000-00805f9b34fb` 形式的 UUID，交給 `AdvertiseData.addServiceUuid()`。Android 以 little-endian 送出，所以空中的順序剛好就是原始 bytes。

## 5. 封包格式

`Tx_Payload` 共 31 bytes，索引從 0 開始：

```
[0..2]   02 01 01          Flags AD（Android 實際送出時是 02 01 1A）
[3..4]   1B 03             長度 27、AD type 0x03
[5..6]   48 46 (mode 0) | 44 4C (mode 1)
[7..8]   4B 4A             固定 magic
[9]      FF
[10]     pid+1
[11]     pid               滾碼／序號（每個指令 +1，0..255 循環；App 重開會從 0 開始）
[12..15] addr[0..3]        遙控器位址（App 第一次配對時隨機產生）
[16]     key               指令碼（見第 7 節）
[17]     dev_id            燈的編號 1..15，0xFF = 這支遙控器的所有燈
[18]     FF
[19]     pid
[20..22] arg0 arg1 arg2    指令參數
[23..24] CRC-16/XMODEM（poly 0x1021、init 0）over [9..21]，little-endian
mode 0:  [25..27] 10 11 12
mode 1:  [25] AA，[26..27] = rnd 的低 16 bit（App 用時間戳）
[28..30] 13 14 15
```

## 6. 混淆演算法

定義 `idx(v) = (v & 0x0F) ^ (v >> 4)`；`K` 在 mode 0 用 `SELFKEY1`、mode 1 用 `SELFKEY2`。依序：

1. 若 `key ≠ 0xB4`（配對指令不做這一步）：
   `k = K[idx(pid)]`，對 i = 18..22：`T[i] = (T[i] ^ k) + K[i-8]`（mod 256）
2. 計算 CRC-16/XMODEM over `T[9..21]`，填入 `T[23..24]`（低位元組在前）。
3. `k2 = K[idx(pid+1)]`，對 i = 9..24：
   - mode 0：`T[i] = (T[i] ^ k2) + K[(i-3) & 0xF]`
   - mode 1：`T[i] = (T[i] ^ k2) + K[i & 0xF]`

```
SELFKEY1 = 1d 04 11 20 98 75 28 46 0b af 43 ac d6 be 89 8e   (.rodata 0x26fc3)
SELFKEY2 = 08 d1 11 02 57 89 82 64 b0 fa 34 ca 6d ed 98 e8   (.rodata 0x26fd3)
```

這兩組表是 App 內建、所有使用者都一樣的常數。

### 解碼

第 3 步用的 `k2` 沒有直接送出，所以解碼時把 256 種可能都試一遍，再用這些條件確認：`T[9] == FF`、`T[10] == T[11]+1`、`K[idx(pid+1)] == k2`，以及 CRC 正確。之後再反推第 1 步，取回參數。實作見 [`python/rxlight/decode.py`](../python/rxlight/decode.py) 和 `rx_decode()`。

## 7. 指令碼

來源：`DLKeyCode`／`BleManager`。

| key | 用途 | args | Java 方法 |
|---|---|---|---|
| `B4` | 配對（對碼） | `AA 66 55`；燈種 5「天境燈」用 `AA EE 55` | `t()` / `u()` |
| `B0` | 刪除裝置（解除配對） | `00 00 00` | `e()` |
| `B3` | 開燈 | `00 00 00` | `s()` |
| `B2` | 關燈 | `00 00 00` | `f()` |
| `B3`/`B2` + dev_id `FF` | 全開／全關 | `00 00 00` | `a(bool)` |
| `B5` | 亮度 | `00, v>>8, v&FF`，v = 0..1000（App 最低送 1） | `d()` |
| `B7` | 色溫 | `00, v>>8, v&FF`，v = 0..1000（0 是暖光，1000 是冷光） | `A()` |
| `CA` | RGB | `R G B` | `v()` |
| `A6` | 夜燈／風扇燈相關 | 依機型 | `c()` / `m()` |
| `A7` | 情境模式 | 161..164、193..196 等 | `B()` / `C()` |
| `A5` / `D4` | 定時 | 時、分、秒 | `o()` / `j()` |
| `C9` `CB` `DE` `C1` `C0` `D3` `D1` `D9` `DA` `DB` `A1` | 律動、速度、風扇等 | 見 `f/c/c/b/b.java` | |

App 開關燈時只送一個 `B3` 或 `B2`，前後都不送 `B5`；開燈後的亮度由燈自己決定。

本專案的韌體與工具只實作了 `B4`、`B0`、`B3`、`B2`、`B5`、`B7`（Python 工具另有 `CA`）。

燈種代碼（新增裝置畫面）：0 照明燈、1 CWRGB 七彩燈、2 CWRGB 幻彩燈、3 調光風扇燈、4 幻彩風扇燈、5 天境燈。

## 8. 配對流程

來源：`AddDeviceFragment`。

1. App 第一次配對時產生 5 byte 隨機位址（實際只送前 4 byte），之後所有燈共用這個位址。
2. dev_id 從 1 開始遞增，到 15 後回到 1。
3. 使用者把燈斷電再上電，App 在幾秒內送出 `B4 AA 66 55`，燈記住「位址＋dev_id」。

本專案的 ESP32 用**自己的**隨機位址，當作一支新的遙控器去配對，所以不會和手機 App 的滾碼互相干擾。

## 9. 範例封包

以下用**範例**位址 `a1b2c3d4`（不是任何真實裝置）、dev_id 1、pid 0、rnd `0x1234` 產生，可以拿來測試自己的實作：

| 指令 | mode | 31 bytes（空中格式） |
|---|---|---|
| 開燈 `B3` | 0 | `02 01 1a 1b 03 48 46 4b 4a 23 4b 0f 54 f9 73 a6 75 8e af ea fb f0 c2 f4 73 10 11 12 13 14 15` |
| 開燈 `B3` | 1 | `02 01 1a 1b 03 44 4c 4b 4a 28 04 9b dd 50 aa ed 6a a1 0b 05 fb ad f3 37 fe aa 34 12 13 14 15` |
| 亮度 500 `B5` | 0 | `02 01 1a 1b 03 48 46 4b 4a 23 4b 0f 54 f9 73 a6 6f 8e af ea fb ef 96 34 d8 10 11 12 13 14 15` |
| 配對 `B4` | 0 | `02 01 1a 1b 03 48 46 4b 4a 23 4b 0f 54 f9 73 a6 6e 8e 89 21 b2 73 71 1a 01 10 11 12 13 14 15` |

解碼任何一個：

```bash
cd python
python3 -m rxlight.decode 02011a1b0348464b4a234b0f54f973a6758eafeafbf0c2f473101112131415
# -> {'mode': 0, 'pid': 0, 'addr': 'a1b2c3d4', 'key': '0xB3', 'dev_id': 1, 'args': '000000', 'rand16': None}
```

## 10. 安全性附註

- 滾碼只有 8 bit，而且 App 重開就歸零，燈不可能嚴格要求遞增，所以錄到一次封包就能重放。
- 這對自建橋接是好事，但也代表在藍牙範圍內的任何人都能控制這類燈。
- 本文件不包含任何使用者的位址或燈具資料，範例位址都是虛構的。

## 11. 實機確認結果

已確認：

1. 色溫值 0 是暖光。其他燈如果相反，韌體 menuconfig 與 Python 工具都有開關可以反轉。
2. 亮度 1 是最暗，1000 是最亮。
3. 燈可以同時記住手機 App 和 ESP32。

沒有量過的數值：

1. 燈上電後的配對時間窗有幾秒。
2. 燈最多能記住幾支遙控器。
