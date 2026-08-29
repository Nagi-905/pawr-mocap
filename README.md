# pawr-mocap — BLE 5.4 PAwR モーションキャプチャシステム

Nordic nRF52832 (FDK HY0020) を用いた、**BLE 5.4 PAwR (Periodic Advertising with Responses)** ベースの無線モーションキャプチャ。  
Master が 10 ms 周期 (100 Hz) で全スレーブを同期制御し、各スレーブが **500 Hz (5 samples/event × 100 Hz)** で計測した IMU データをmicroSD に保存する。

> **検証状況**: 実機検証は **Master 1 台 + Slave 2 台 (1:2) まで確認済み**。  
> 3 台以上 (最大 6) はビルド構成・プロトコル上は対応済みだが、**未検証**。

---

## サブプロジェクト

| ディレクトリ | 役割 |
|-------------|------|
| [`mocap_adv/`](mocap_adv/) | **Master** — PAwR を送出し、応答を集めて microSD に保存 |
| [`mocap_sync/`](mocap_sync/) | **Slave** — IMU を 500 Hz で計測し、自分の slot で応答 |
| [`tools/`](tools/) | **変換ツール** (PC) — bin から CSV への変換 (依存なし) |

---

## システム構成

![system overview](image/system.svg)

### データフォーマット

![data format](image/format.svg)

## 使い方の流れ

1. 各スレーブに NUS で slot (0..5) を割り当てる
2. Master を起動 → スレーブを発見して onboard → READY
3. SW で計測開始 → 10 ms 毎に全スレーブから応答を回収して microSD に保存
4. SW で計測停止 → 保存完了音を確認して microSD を取り出す
5. PC で CSV に変換して解析 (`python tools/bin2csv.py <file.bin>`)

---

## デバッグモード

Master / Slave とも、**SW を押しながら電源を入れる**とデバッグモードに入る。操作は共通。

| 操作 | 動作 |
|---|---|
| 短押し | mode を 0 → 1 → 2 → 3 → 0 と巡回 (低い短音 700 Hz、LED 2 個に 2 進表示) |
| 1.5 秒長押し | 確定 (下降音 900→700 Hz)。以降は通常動作に合流する |

確定するまで抜けないので、誤って入ったときは電源を入れ直す。

---

## ビルド / 書き込み (共通)

両ファームとも **nRF Connect for VSCode** でビルドする。

1. VSCode で `mocap_adv/` または `mocap_sync/` を開く
2. nRF Connect 拡張の **Add build configuration**
   - **Board**: `HY0020/nrf52832` (各リポジトリの `boards/FDK/HY0020/` を使う)
   - カスタムボードなので **Extra CMake arguments** に
     `-DBOARD_ROOT=<プロジェクトの絶対パス>` を追加
   - 設定値を変えたい場合も同じ欄に `-D...` を足す (詳細は各 README の「設定変更」)
3. **Build** → **Flash**

> **書き込みの注意 (nRF52832)**: 個体設定によっては APPROTECT が有効で、書込前に
> チップ全体の recover (erase) が必要な場合がある (詳細は Nordic の nRF52832
> 製品仕様書 / errata を参照)。CMSIS-DAP プローブを使う場合は拡張標準の
> nrfjprog/J-Link ではなく **pyocd / openocd** で書き込む。
> **recover するとスレーブの NVS も消える**ので、書込後に slot を再割り当てすること。

---

## パケットとファイルの形式 (共通)

スレーブからの Response は **64 B 固定**。マスターは全 slot 分を集めて
**396 B/event** で microSD に保存する。バイト構造は上の図を参照。

```
Offset  Size  Field
0       2     Event Counter (uint16, little-endian)
2       1     Node ID (0..5)
3       1     Flags
                bit 0: Buffer Overflow
                bit 1: IMU Error
                bit 2: SPI Error
                bit 3: Sync Lost
                bit 4-5: Battery bucket (0=<25%, 3=>=75%)
                bit 6-7: Reserved
4       60    IMUSample[5]  (Gyro X/Y/Z + Accel X/Y/Z, 各 int16 LE)
```

サンプルの時刻は `event_counter × 10 ms + sample_index × 2 ms`。

---

## 主要な仕様

| 項目 | 値 |
|---|---|
| サンプリング | 500 Hz (6軸: 加速度 ±8 g / 角速度 ±2000 dps) |
| PAwR 周期 | 10 ms (1 event = 5 サンプル/ノード) |
| ノード数 | 最大 6 (Response Slot 0..5) |
| 保存フォーマット | 396 B/event (12 B ヘッダ + 64 B × 6 slot) |
| 無線 | Bluetooth 5.4 PAwR, PHY 2M, TX +4 dBm |

各ファームの詳細・ビルド方法は、それぞれの README を参照。

---

## ライセンス

MIT License — 詳細は [LICENSE](LICENSE) を参照。リポジトリ全体に適用される。

---

## 謝辞

ファームウェアの実装・デバッグ・ドキュメント整備は、
Anthropic の **Claude (Claude Code)** の協力を得て進めた。