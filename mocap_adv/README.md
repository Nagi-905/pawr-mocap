# mocap_adv — PAwR Motion Capture Master

Nordic nRF52832 (FDK **HY0020**) 上で動作する、BLE 5.4 PAwR モーションキャプチャの
**マスターノード**。10 ms 周期で PAwR を送出し、最大 6 スレーブの応答を microSD に保存する。

スレーブ側は [`../mocap_sync/`](../mocap_sync/)、システム全体は
[ルートの README](../README.md)。

---

## システム構成

![master hardware](image/master.svg)

### 動作フロー

![master flow](image/master_flow.svg)

---

## 設定変更

`src/common.h` の `#define` を書き換える (VSCode の Extra CMake arguments に
`-DEXTRA_CFLAGS=-D...` を足してもよい)。

| 変えたいもの | 定数 | 既定 | メモ |
|---|---|---|---|
| ノード数 | `NUM_NODES` | 6 | 1〜6。上限 6 は PAwR のタイミング制約から |
| SD を必須にするか | `SD_LOG_ONLY_ALLOWED` | 1 | 1 = SD 無しでも計測 (デバッグ) / 0 = SD 必須 (本番) |
| PAwR タイミング | `PAWR_RESPONSE_DELAY_HCI` 等 | — | `delay + spacing × N < 10 ms` を `_Static_assert` が検証 |
| 電池レンジ [mV] | `BAT_MV_FULL` / `BAT_MV_EMPTY` | 4200 / 3000 | 電池種別に合わせる |
| 電池測定周期 [秒] | `BATTERY_INTERVAL_SEC` | 60 | — |

ビルド手順は [ルートの README](../README.md#ビルド--書き込み-共通) を参照。

---

## 操作と通知

| 操作 | 動作 |
|---|---|
| 電源 ON | スレーブを探して onboard → READY (LED1 点灯) |
| SW 押下 | 計測開始 (LED1 が 1 Hz 点滅) |
| SW 押下 | 計測停止 → SD に保存 → **保存完了音** |
| SW を押しながら電源 ON | [デバッグモード](../README.md#デバッグモード) |

**保存完了音が鳴ってから microSD を抜くこと**。計測中は FAT を書かないため、
音を待たずに抜くとそのセッションは失われる。

異常時は音と LED で知らせる:

| 状態 | 通知 |
|---|---|
| SD 保存失敗 / 計測の自動終了 | エラー音 + 両 LED の高速点滅 (SW 押下で解除) |
| 電池低下 | 起動時と 60 秒ごとに UART へ出力 |

---

## UART 出力

計測中は出力しない (printk が PAwR のタイミングを乱すため)。計測終了時に 1 行だけ出す:

```
[REC] rx=737 skip=36 (loss=4.6%) miss=0 drop=0
```

- `skip` … 記録できなかったイベント数 (2.4 GHz 干渉による欠損)
- `drop` … SD が遅れて捨てたイベント数 (正常なら 0)

IMU の実データは SD の `event_%04u.bin` に入る。形式は
[ルートの README](../README.md#パケットとファイルの形式-共通) を参照。

---

## デバッグ用 GPIO (P0.30)

`src/debug.h` がロジアナ用のパルスを出す。`DBG_ENABLE` を 0 にすると
マクロが空展開され、オーバーヘッドはゼロになる。

---

## ライセンス

MIT License — 詳細はリポジトリルートの [LICENSE](../LICENSE) を参照。
