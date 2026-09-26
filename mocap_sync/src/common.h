#ifndef COMMON_H
#define COMMON_H

/* スレーブ側のコンパイル時定数を集約。NODE_ID 等は -D で上書き可能。 */

#include <stdint.h>

/* Node ID (= PAwR Response Slot) の未割当値。実運用値 0..5 は起動時に NUS 経由で
 * 受け取り、Zephyr settings で Flash に保存する。ble.c 内部で管理。
 *   参照: ble.c */
#define NODE_ID_UNASSIGNED   0xFFU

/* PAwR Response Slot 数 (= 最大ノード数 6)。 */
#define NODE_SLOT_MAX        6U

/* デバッグ用 slot 固定。この値を直接書き換えて切り替える。
 * N(>=0)=その slot に固定 / -1=本番(flash・NUS 割当を使う)。 */
#ifndef DEBUG_FIXED_SLOT
#define DEBUG_FIXED_SLOT     1
#endif

/* センシング周波数 [Hz]
 *   参照: timer.c, spim.c */
#define SAMPLE_RATE_HZ   500U

/* PAwR 周期 [ms]
 *   参照: ble.c (現状は整合確認のみ) */
#define PAWR_PERIOD_MS   10U

/* 1 PAwR イベントあたりのサンプル数 (500Hz × 10ms = 5)
 *   参照: spim.c, timer.c, ble.c */
#define SAMPLE_COUNT_PER_EVENT (SAMPLE_RATE_HZ * PAWR_PERIOD_MS / 1000U)

/* 1 IMU サンプルのバイト数 (6軸 × int16)
 *   参照: LSM6DSV16X.c, spim.c, ble.c */
#define IMU_SAMPLE_SIZE      12U

/* スレーブ→マスター送信パケットサイズ
 * = Event Counter(2) + Node ID(1) + Flags(1) + IMUSample[5](60) = 64
 *   参照: ble.c */
#define SLAVE_PACKET_SIZE    (4U + IMU_SAMPLE_SIZE * SAMPLE_COUNT_PER_EVENT)

/* Master の PAwR subevent payload レイアウト (mocap_adv と一致させる):
 *   [0]=AD len [1]=0xFF(mfg) [2..3]=company [4..5]=event counter [6]=recording flag
 * slave は offset 6 の recording フラグで計測 ON/OFF を判定する。 */
#define SUBEVENT_REC_FLAG_OFF   6U

/* IMU SPI クロック [Hz]
 *   参照: spim.c, spi.c */
#define IMU_SPI_FREQ         8000000U

/* IMU / microSD の SPI ピン。CS は GPIOTE で叩くので nrfx には渡さない。 */
#define SPI_SCK_PIN          4U
#define SPI_MOSI_PIN         3U
#define SPI_MISO_PIN         5U
#define SPI_CS_PIN           2U

/* ---------------------------------------------------------
 * 電池電圧レンジ [mV]  (デフォルトは 1S LiPo / LIR2450 想定)
 *
 * 電池種別ごとの目安:
 *   LiPo/Li-ion 1S / LIR2450:  FULL=4200  EMPTY=3000  (default)
 *   CR2450 / CR2032 (一次):     FULL=3000  EMPTY=2000
 *   ML2032 (二次 Mn-Li):        FULL=3100  EMPTY=2500
 *   AA/AAA alkaline x2:         FULL=3200  EMPTY=1800
 *   AA/AAA alkaline x3:         FULL=4800  EMPTY=2700
 *
 * 変更するときはこの値を直接書き換えるだけ。参照: battery.c
 * --------------------------------------------------------- */
#define BAT_MV_FULL   4200U
#define BAT_MV_EMPTY  3000U

_Static_assert(BAT_MV_FULL > BAT_MV_EMPTY, "BAT_MV_FULL must be > BAT_MV_EMPTY");

/* Battery ADC 測定周期 [秒] — 電源負荷を抑えるため長めに */
#ifndef BATTERY_INTERVAL_SEC
#define BATTERY_INTERVAL_SEC  30U
#endif

_Static_assert(SAMPLE_COUNT_PER_EVENT == 5, "SAMPLE_COUNT_PER_EVENT must be 5");
_Static_assert(SLAVE_PACKET_SIZE     == 64, "SLAVE_PACKET_SIZE must be 64");

/* ---------------------------------------------------------
 * パケット Flags バイトのビット割当
 * --------------------------------------------------------- */
#define FLAGS_BUFFER_OVERFLOW  (1U << 0)
#define FLAGS_IMU_ERROR        (1U << 1)
#define FLAGS_SPI_ERROR        (1U << 2)
#define FLAGS_SYNC_LOST        (1U << 3)
/* bits 4-5: battery bucket (0..3, 25% 刻み) */
#define FLAGS_BATTERY_SHIFT    4U
#define FLAGS_BATTERY_MASK     (0x3U << FLAGS_BATTERY_SHIFT)
/* bits 6-7: reserved */

#endif
