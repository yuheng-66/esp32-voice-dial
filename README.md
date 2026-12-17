# Hank｜隨身語音控制器

用 Waveshare ESP32-S3-Touch-AMOLED-1.75C 和 macOS 接收程式做成的無線語音控制器。圓形觸控螢幕整合語音輸入、AI 助理快捷鍵與用量查詢。

## Touchscreen demo

<p align="center"><img src="demo/hank.gif" width="360" alt="Hank timer, animated Samoyed and task list"></p>

**[18-second MP4](demo/hank.mp4)** · **[Interactive HTML](demo/index.html)**

Download the HTML file and open it locally. Tap the timer below the three shortcuts, then tap the task under the countdown. Check the first circle, select the next task by its title, pause and resume the timer, then tap **Back**. Reload to reset the sample tasks.

The preview runs offline. The yellow rings in the video mark simulated touches. The shortcut buttons are visual placeholders. No audio, Bluetooth, or live task data is used. The preview includes newer focus features than this firmware snapshot. The Samoyed frames come from a supplied screen recording and are excluded from the public demo.

## Project overview

I built a pocket voice controller that pairs a touchscreen shortcut with a wireless microphone. The ESP32-S3 sends keyboard events over BLE HID and compressed audio over a separate GATT stream. On the Mac, a Swift receiver decodes audio and feeds a virtual input through Core Audio.

**[Early interface study](screen-render-sheet.png)** · This artwork predates the current firmware.

For a receiver check without hardware, decode a synthetic packet with sequence 42, reject a truncated packet and an ADPCM index above 88, then feed 640 constant mono samples into the empty ring. Expect 1,920 stereo frames at the same amplitude followed by silence. This checks the receiver independently of radio quality and battery life.

## 主要功能

- **麥克風**：右 Command。待命時按下會先播放約 0.1 秒的提示音。板子開始透過 BLE 送音並顯示動畫後，再送出快捷鍵。單次收音上限為 2 分鐘。
- **GPT**：右 Command ＋ 右 Shift，可對應 Typeless 的另一組語音操作。
- **Enter**：送出鍵盤 Enter。
- **收音回饋**：嘴型依音量變化。點臉顯示按鍵，再按亮起的語音鍵停止。
- **用量與任務**：頂端可展開 Codex、Gemini A／B、Grok 的每週與五小時剩餘額度。底部顯示執行中或剛完成的 Bot，完成提示音避開收音時間。
- **電池待命**：未插 USB 且 5 分鐘無觸控或收音時自動關機。用側邊 PWR 鍵開機。

## 架構

板載麥克風 → ESP32-S3（16 kHz 單聲道、IMA ADPCM）→ 加密 BLE GATT → Swift/Core Audio → BlackHole 2ch（48 kHz）→ Typeless。快捷鍵另走 BLE HID；額度和 Bot 狀態則由 Mac 經 BLE 回傳。

| 資料 | Mac 端來源 |
| --- | --- |
| Codex、Bot 狀態 | 本機 OpenMausBot |
| Gemini A／B | Antigravity CLI 的兩個獨立登入環境 |
| Grok | CodexBar CLI |

來源可獨立停用或保留空白，語音與按鍵可獨立運作。當某個時段無資料，畫面顯示 `--`。使用量輪詢僅傳送板上顯示所需的數字和狀態。

## 本機建置

1. 安裝 PlatformIO Core，於專案目錄執行 `pio run -e touch-ble-keyboard-ble-mic`。
2. 用支援的實體板及既有 16 MB 分割配置部署。若目標已使用相同 bootloader 和分割表，應用程式映像為 `.pio/build/touch-ble-keyboard-ble-mic/firmware.bin`，位址為 `0x10000`。首次安裝需完整建置和上傳流程。
3. macOS 安裝 BlackHole 2ch 和 Xcode Command Line Tools，再執行 `mac-ble-mic/build.sh` 與 `mac-ble-mic/install-agent.sh`。首次啟動需允許藍牙。
4. 配對 `S3 Wireless Mic Keys`，在 Typeless 選擇 **BlackHole 2ch**，設定對應快捷鍵。用量顯示需要相應的 Mac 本機工具及登入。

透過 USB 串列埠（115200 baud）送 `?` 可查記憶體、BLE 音訊計數與連線狀態，待命時送 `!` 可試播完成音。

## 驗證與限制

- 實機藍牙配對自動重連、額度更新，以及由板載麥克風到 Typeless 的語音轉錄已確認。
- 本版修正「動畫晚於 Typeless 啟動」：第一個可送出的音訊封包後才進入動畫並送開始快捷鍵。實機序列紀錄確認提示音、動畫和快捷鍵的順序。
- 最新編譯統計為約 **46.5 KiB 靜態 RAM** 與 **1.16 MiB Flash**。這是建置用量。
- 完整電池續航、2 分鐘自動停止及長時間重連仍待完整驗證。收音清晰度會受距離和環境噪音影響。
- `screen-render-sheet.png` 是生成早期按鍵圖資的素材，最新介面由韌體繪製。

第三方來源與原始授權聲明見 [scripts/NOTICE.md](scripts/NOTICE.md)。本專案與所提及的品牌及服務無官方關係。
