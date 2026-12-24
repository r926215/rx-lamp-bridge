# firmware

ESP-IDF＋esp-matter 韌體：ESP32 同時是 Matter（Wi-Fi）燈和 BLE 遙控器。

- 目標晶片：ESP32-C6、ESP32-C5
- 版本：ESP-IDF v6.0.2、esp-matter release/v1.6.1
- 建置：[../docs/build-firmware.md](../docs/build-firmware.md)
- 加入 Google Home 與燈的配對：[../docs/google-home.md](../docs/google-home.md)
- 程式架構：[../docs/architecture.md](../docs/architecture.md)

這個資料夾不是完整的 ESP-IDF 專案，要先用 `make_project.sh` 套在 esp-matter 的 `examples/light` 上：

```bash
bash make_project.sh /path/to/rx-matter-build
```

| 檔案 | 內容 |
|---|---|
| `main/app_main.cpp` | Matter 端點、屬性回呼、狀態同步、`rx` 序列埠指令、自訂配對碼 |
| `main/rx_ble.c/.h` | NimBLE 廣播發送與被動掃描 |
| `main/rx_protocol.c/.h` | 協定編碼／解碼（見 [../docs/protocol.md](../docs/protocol.md)） |
| `main/rx_wave.c/.h` | 揮手感測器的判斷（見 [../docs/wave-sensor.md](../docs/wave-sensor.md)） |
| `main/rx_button.c/.h` | 按鈕短按／長按的判斷 |
| `main/rx_led.c/.h` | WS2812 LED 狀態燈 |
| `main/Kconfig.projbuild` | menuconfig 的「RX lamp bridge」選單 |
| `sdkconfig.rx.defaults` | 附加到範例設定的選項 |
| `sdkconfig.rx.defaults.esp32c6` | 只用在 ESP32-C6 的選項 |
| `test/` | 在電腦上和 Python 版比對、測試揮手與按鈕判斷 |

```bash
# 在 repo 根目錄
gcc -O2 -o /tmp/host_test firmware/test/host_test.c firmware/main/rx_protocol.c
python3 -I firmware/test/compare_with_python.py python /tmp/host_test
```
