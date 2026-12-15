# Python 工具（`python/`）

`python/rxlight` 是協定的 Python 參考實作，也是最早的橋接方案：在一台 Linux 主機上用藍牙接收器發送廣播，再透過 MQTT 接進 Home Assistant。現在主要的方案是 ESP32 韌體，這些工具仍然適合用來：

- 監聽並解碼手機 App 的封包（找出 App 的位址和燈的 dev_id）
- 在電腦上乾跑、印出封包
- 驗證 C 版和原生碼
- 已經有 Home Assistant 的人，用 MQTT 橋接接進去

需要 Python 3（Docker 映像用 3.12）與 Linux 的 BlueZ。發送和監聽要 root 或 `CAP_NET_RAW`。以下指令都在 `python/` 資料夾裡執行。

## 監聽手機 App（只聽不送）

```bash
sudo python3 -m rxlight.sniff --scan      # 然後在手機 App 按開／關
#   -> {'mode': 0, 'pid': 12, 'addr': 'a1b2c3d4', 'key': '0xB3', 'dev_id': 1, ...}   （範例值）
```

## 解碼一個錄到的封包

```bash
python3 -m rxlight.decode 02.01.1A.1B.03.48.46.4B.4A....
```

接受用點、冒號、空白分隔或連續的 hex，長度 31、28 或 26 bytes 都可以。

## 命令列工具

```bash
# 建立設定：和手機共用同一個位址，就不用重新配對
python3 -m rxlight.cli --state data/rxlight.json set-addr a1b2c3d4
python3 -m rxlight.cli --state data/rxlight.json add living --dev-id 1 --type 0

# 乾跑：只印出封包
python3 -m rxlight.cli --state data/rxlight.json --backend print on living

# 真的送（會讓燈動作）
sudo python3 -m rxlight.cli --state data/rxlight.json on living
sudo python3 -m rxlight.cli --state data/rxlight.json brightness living 300
```

其他子指令：`show`、`off`、`cct`、`rgb`、`pair`、`unpair`、`all-on`、`all-off`。

也可以不共用手機位址，讓主機當一支新的遙控器：用預設的隨機位址，燈斷電再上電後馬上執行 `pair`。

發送後端：

| 後端 | 說明 |
|---|---|
| `hci`（預設） | raw HCI socket，快而精確；BlueZ 正在用 extended advertising 時會出現 `status 0x0C (Command Disallowed)` |
| `btmgmt` | 透過 BlueZ 的 `btmgmt add-adv`，較慢但不會和 BlueZ 衝突 |
| `print` | 不發送，只印出 |

## MQTT 橋接＋Home Assistant

每盞燈透過 MQTT discovery 在 Home Assistant 出現一個 `light` 實體（開關、亮度、色溫）。燈不回報狀態，所以橋接器自己記狀態。

```bash
cd python
mkdir -p data          # 放 rxlight.json（遙控器位址、燈、滾碼）
docker compose up -d --build
```

`docker-compose.yml` 裡的環境變數：`MQTT_HOST`、`MQTT_PORT`、`MQTT_USER`、`MQTT_PASS`、`RX_BACKEND`（`hci`／`btmgmt`）、`RX_HCI`（藍牙介面編號）、`RX_CCT_WARM_IS_0`（色溫方向相反時設成 0）。`data/` 已在 `.gitignore` 裡，不會被提交。

要再接到 Google Home，可以用 Home Assistant Matter Hub 把 HA 的燈以 Matter 分享出去。另一個現成選擇是 HACS 的 ha-ble-adv 整合，它支援同系的 ZhiMeiDengKong 編碼，但是否和這一版 App 完全相容沒有確認過。

## 對 APK 原生碼驗證

```bash
pip install unicorn pyelftools
python3 -I tools/verify_against_native.py path/to/libmsglibrary.so .
# matched 3001 of 3001
```

`libmsglibrary.so` 要自己從 APK（`lib/arm64-v8a/`）取出，本 repo 不附。腳本裡的位址（GOT、函式入口）是對 v2.5 這一版寫死的。
