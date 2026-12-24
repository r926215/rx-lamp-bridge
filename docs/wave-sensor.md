# 揮手開關燈與換成 ESP32-C6-Zero

> **揮手感測器還沒在實機上確認過**，目前只有判斷邏輯通過電腦測試。BOOT 鍵和 LED 已在實機確認正常。

ESP32-C6-Zero（-M 是已焊好排針的版本）放在牆壁開關的位置，接一顆感測器。揮一下手或遮住感測器，就切換第 0 盞燈。牆壁開關保持在「開」並蓋起來，燈就不會被誤關斷電。

揮手改的是 Matter 的 OnOff 屬性，所以 Google Home 的狀態會跟著變。沒有 Wi-Fi 時照樣能開關燈。

## 接線

目前支援**數位輸出**的感測器，例如紅外線避障模組（FC-51 類，擋住時輸出低電位）：

| 感測器 | ESP32-C6-Zero |
|---|---|
| VCC | 3V3（**不要接 5V**，GPIO 只能承受 3.3 V） |
| GND | GND |
| OUT | GPIO2 |

- 要換腳位，改 menuconfig 的「GPIO of a wave / cover sensor」。避開 4、5、8、9、15（開機設定腳）和 12、13（USB）。
- 擋住時輸出高電位的感測器，要關掉「Wave sensor output is low…」。
- 還沒有感測器時，用杜邦線把 GPIO2 碰一下 GND，效果等於揮一次手。

## 板上的 BOOT 鍵和 LED

不用接任何東西就能用，也可以當感測器的備援：

- **短按 BOOT**：開／關第 0 盞燈，和揮手一樣。
- **按住 BOOT 3 秒**：配對第 0 盞燈，按著不放每 1.5 秒重送一次。

### LED 燈號

| 燈號 | 意思 |
|---|---|
| 紅光持續閃（每 1.5 秒一下） | 沒連上 Wi-Fi，或還沒加入 Google Home |
| 綠光亮 5 秒後熄滅 | 已加入 Google Home，而且 Wi-Fi 連上了 |
| 不亮 | 連線正常 |
| 白光閃一下 | 開關燈：揮手、短按 BOOT、Google 語音／Google Home App、手機 App（要先設定 `rx follow`）；或打了 `rx on`／`off`／`bri`／`cct`／`unpair` |
| 藍光閃三下 | 送出燈的配對指令（長按 BOOT 或 `rx pair`） |

白光和藍光會插播，結束後回到原本的紅光或綠光。閃紅光時還是可以試著揮手或按 BOOT：只是 Wi-Fi 斷線的話燈照樣會動；如果正在等待加入 Google Home，藍牙被占用，指令會被略過。

白光和藍光只表示 C6 收到操作，燈不會回報是否成功。用 Google 或手機 App 調亮度、色溫時不閃。

**插電或重開機時不要按著 BOOT**，否則會進入燒錄模式。

## 判斷方式

- 擋住 20 ms 以上算一次，一直遮著也只算一次。
- 手離開 300 ms 以上，才會接受下一次。
- 開機時感測器就被擋住的話不會觸發，要先離開一次。

數值在 `firmware/main/rx_wave.h`，邏輯可以在電腦上測：

```bash
gcc -O2 -o /tmp/wave_test firmware/test/wave_test.c firmware/main/rx_wave.c && /tmp/wave_test
```

## 安裝

- 用 USB 充電器供電，插在**不受那個牆壁開關控制**的插座。
- 不要從開關盒裡的市電取電；要改線請找合格電工。
- 蓋子要能拆：燈重新配對時需要用牆壁開關斷電再上電。
- 感測器前面開孔，不要隔著透明蓋，反射可能讓它一直觸發。用模組上的可變電阻把距離調到約 5～10 cm。

## 從 ESP32-C5 換過來

C5 的 build 資料夾不能直接給 C6 用，要重建。以下在容器裡執行：

```bash
cd /work
# 帶走配對密碼、燈數等設定；腳位相關的不帶，免得蓋掉 C6 的預設值
grep -E '^(# )?CONFIG_RX_' rx-matter-build/sdkconfig | grep -vE '_LED_|_BUTTON_|_WAVE_' > my-rx.defaults
bash rx-lamp-bridge/firmware/make_project.sh /work/rx-matter-c6
cat my-rx.defaults >> rx-matter-c6/sdkconfig.defaults
cd rx-matter-c6
idf.py set-target esp32c6
grep -E 'CONFIG_RX_|USB_SERIAL_JTAG=y' sdkconfig      # 確認設定
idf.py build
idf.py -p /dev/ttyACM0 erase-flash flash monitor
```

`my-rx.defaults` 裡有配對密碼，不要 commit。找不到序列埠或燒錄連不上時，按住 BOOT 再插 USB。

1. 拔掉 C5 的電源，但先不要清除它，萬一有問題可以換回來。
2. 在 Google Home App 移除 C5 那盞燈，再把 C6 加入（見 [google-home.md](google-home.md)）。C6 只支援 2.4 GHz Wi-Fi。
3. 用牆壁開關把燈斷電，按住 C6 的 BOOT 鍵，看到藍光開始閃之後把燈上電，等燈閃一下再放開。也可以在燈上電後幾秒內打 `rx pair 0`。C6 有自己的遙控器位址，所以一定要重新配對。
4. 測試 `rx off 0`、`rx on 0`，再測短按 BOOT 和揮手。手機 App 不用重新配對，可以和 C6 同時使用。
5. 有設定過 `rx follow` 的話要重新設定，它存在 C5 的 NVS 裡。
