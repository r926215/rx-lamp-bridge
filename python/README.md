# python

`rxlight`：協定的 Python 參考實作，以及在 Linux 主機上用的工具（監聽並解碼手機 App 的封包、命令列發送、MQTT＋Home Assistant 橋接、對 APK 原生碼驗證）。

說明：[../docs/python-tools.md](../docs/python-tools.md)

| 檔案 | 內容 |
|---|---|
| `rxlight/encoder.py` | `DELI_Pack_Encode` 的 Python 版 |
| `rxlight/decode.py` | 把錄到的封包解回位址／dev_id／指令 |
| `rxlight/sniff.py` | 監聽手機 App 的廣播並解碼（只聽不送） |
| `rxlight/advertiser.py` | 用 raw HCI 或 `btmgmt` 發送廣播 |
| `rxlight/commands.py` | 開關、亮度、色溫、配對等高階指令與狀態檔 |
| `rxlight/cli.py` | 命令列工具 |
| `rxlight/mqtt_bridge.py` | MQTT＋Home Assistant discovery |
| `tools/verify_against_native.py` | 用 Unicorn 執行 APK 原生碼來比對 encoder |
| `Dockerfile`, `docker-compose.yml` | MQTT 橋接的部署 |
