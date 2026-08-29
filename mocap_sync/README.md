# mocap_sync — PAwR Motion Capture Slave

Nordic nRF52832 (FDK **HY0020**) 上で動作する、BLE 5.4 PAwR モーションキャプチャの
**スレーブノード**。マスターの PAwR 受信をトリガに LSM6DSV16X (6 軸 IMU) を 500 Hz で
サンプリングし、前周期の 5 サンプル (60 B) + ヘッダ 4 B = 64 B を自分の応答スロットで返す。

サンプリングは TIMER + PPI + SPIM のハードウェアで生成し、CPU は BLE 受信と
SPIM 発行のみ介在する。

マスター側は [`../mocap_adv/`](../mocap_adv/)、システム全体は
[ルートの README](../README.md)。

---

## システム構成

![slave hardware](image/slave.svg)

### 動作フロー (10 ms サイクル)

![slave flow](image/slave_flow.svg)

RADIO (応答) と SPIM (サンプリング) は別ペリフェラルなので、応答スロットの位置に
関わらずサンプリングを妨げない。

---

## Node ID (slot) の割り当て — NUS

Slot は起動後に**スマホから NUS (Nordic UART Service) で割り当てる**。
Flash に永続化されるので初期セットアップ 1 回だけで済む。

1. 電源を入れる (未割当なら Adv 名は `HY0020`)
2. **nRF Connect for Mobile** で `HY0020` に接続し、UART (NUS) を開く
3. コマンドを送る

| 送信 | 応答 | 用途 |
|---|---|---|
| `SLOT n` (n = 0..5) | `OK` / `NG` | Slot 割当 (Flash 保存) |
| `SLOT R` | `OK` | 未割当にリセット |
| `GET` | `SLOT=n` / `SLOT=UNASSIGNED` | 現在値の確認 |

割当に成功すると Adv 名が `HY0020-n` に変わり、電源を入れ直しても Flash から復元される。
複数ノードでは各機に**重複しない slot** を割り当てること。マスターは `HY0020-` で
始まる名前だけを onboard するので、未割当機は無視される。

---

## 設定変更

`src/common.h` の `#define` を書き換える (VSCode の Extra CMake arguments に
`-DEXTRA_CFLAGS=-D...` を足してもよい)。

| 変えたいもの | 定数 | 既定 | メモ |
|---|---|---|---|
| slot の決め方 | `DEBUG_FIXED_SLOT` | 1 | N (>= 0) = その slot に固定 (デバッグ) / -1 = NUS・Flash の割当を使う (本番) |
| サンプリング周波数 | `SAMPLE_RATE_HZ` | 500 | マスターと一致させる |
| SPI クロック | `IMU_SPI_FREQ` | 8 MHz | — |
| 電池レンジ [mV] | `BAT_MV_FULL` / `BAT_MV_EMPTY` | 4200 / 3000 | 電池種別に合わせる |
| 電池測定周期 [秒] | `BATTERY_INTERVAL_SEC` | 30 | — |

IMU のレンジや ODR は `src/LSM6DSV16X.c` の `lsm6dsv16x_init` で設定している
(既定: ODR 1920 Hz / 加速度 ±8 g / 角速度 ±2000 dps)。
物理量への換算係数はデータシートの感度値に合わせること。

ビルド手順は [ルートの README](../README.md#ビルド--書き込み-共通) を参照。

---

## LED とブザー

| 表示 | 意味 |
|---|---|
| Sync LED (P0.12) 点灯 | PAwR 同期が確立している |
| Meas LED (P0.16) 点灯 | マスターが計測中 |
| 起動音 | 電源投入・初期化完了 |

SW (P0.07) を押しながら電源を入れると [デバッグモード](../README.md#デバッグモード) に入る。

送信するパケットの形式は
[ルートの README](../README.md#パケットとファイルの形式-共通) を参照。

---

## デバッグ用 GPIO (P0.30)

`src/debug.h` がロジアナ用のパルスを出す。ビルド時に `DBG_ENABLE=0` を定義すると
マクロが空展開され、オーバーヘッドはゼロになる。

---

## ライセンス

MIT License — 詳細はリポジトリルートの [LICENSE](../LICENSE) を参照。
