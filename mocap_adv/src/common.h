#ifndef COMMON_H
#define COMMON_H

/* マスター側のコンパイル時定数を集約。設定は各 #define を書き換える。 */

#include <stdint.h>

/* ---------------------------------------------------------
 * ノード構成
 * --------------------------------------------------------- */

/* ノード数 (= Response Slot 数)。既定かつ最大 6。
 * PAwR タイミング (delay + slot_spacing×N < subevent_interval) に最も余裕がある
 * 値 (余裕 2500us) を上限とする。-DNUM_NODES=N で 1〜6 に上書き可能。 */
#ifndef NUM_NODES
#define NUM_NODES            6U
#endif

/* スキャン時に見つけるスレーブの Adv 名プレフィックス。
 * スレーブ側は "HY0020" (未割当) / "HY0020-N" (割当済み) を出す。
 * マスターは "HY0020-" 付きだけを PAST 対象にする (未割当は無視)。
 *   参照: ble.c device_found */
#define SLAVE_NAME_PREFIX    "HY0020-"


/* ---------------------------------------------------------
 * サンプリング / パケット (スレーブと一致させる)
 * --------------------------------------------------------- */

#define SAMPLE_RATE_HZ           500U
#define PAWR_PERIOD_MS           10U
#define SAMPLE_COUNT_PER_EVENT   (SAMPLE_RATE_HZ * PAWR_PERIOD_MS / 1000U)  /* 5 */
#define IMU_SAMPLE_SIZE          12U    /* 6軸 × int16 */
#define SLAVE_PACKET_SIZE        (4U + IMU_SAMPLE_SIZE * SAMPLE_COUNT_PER_EVENT)  /* 64 */


/* ---------------------------------------------------------
 * PAwR タイミング (HCI 単位)
 * --------------------------------------------------------- */

/* Periodic Advertising Interval = 10 ms = 8 × 1.25 ms */
#define PAWR_INTERVAL_HCI            0x08

/* Subevent Interval = 10 ms (num_subevents=1 なので実質周期と同じ) */
#define PAWR_SUBEVENT_INTERVAL_HCI   0x08

/* Subevent 数 (1 subevent 内に全ノードの slot が入る構成) */
#define PAWR_NUM_SUBEVENTS           1U

/* Response Delay = 3.75 ms = 3 × 1.25 ms
 * slot 0 の deadline = この値。controller→host→controller の応答遅延
 * (slave の 500Hz センシング割込下で数 ms) を吸収するため広げてある。
 * 10 ノード制約: delay + 10 × slot_spacing(625us) <= subevent_interval(10ms)
 * → delay の上限は 3.75ms。ここが 10 ノード運用でのぎりぎり。 */
#define PAWR_RESPONSE_DELAY_HCI      0x03

/* Response Slot Spacing = 625 µs = 5 × 0.125 ms
 * 550 µs が理想だが、HCI 粒度 (125 µs) に載る 625 µs で丸め。
 * 2M PHY で 64 B 送信 (~328 µs) + 余裕 297 µs。 */
#define PAWR_RESPONSE_SLOT_SPACING_HCI  0x05

/* µs 換算 (静的検証用) */
#define PAWR_SUBEVENT_INTERVAL_US    (PAWR_SUBEVENT_INTERVAL_HCI * 1250U)
#define PAWR_RESPONSE_DELAY_US       (PAWR_RESPONSE_DELAY_HCI * 1250U)
#define PAWR_RESPONSE_SLOT_SPACING_US (PAWR_RESPONSE_SLOT_SPACING_HCI * 125U)


/* ---------------------------------------------------------
 * Subevent payload レイアウト (スレーブと一致させる)
 *
 *   [0]=AD len [1]=0xFF(mfg) [2..3]=company [4..5]=event counter [6]=recording
 *
 * スレーブは offset SUBEVENT_REC_FLAG_OFF の値で計測 ON/OFF を判定する。
 * (../mocap_sync/src/common.h の同名定数と必ず一致させること)
 * --------------------------------------------------------- */
#define SUBEVENT_REC_FLAG_OFF   6U
#define SUBEVENT_PAYLOAD_LEN    (SUBEVENT_REC_FLAG_OFF + 1U)   /* 7 */
#define SUBEVENT_AD_LEN         (SUBEVENT_PAYLOAD_LEN - 1U)    /* len バイトを除く */


/* ---------------------------------------------------------
 * Flags バイトのビット定義 (スレーブと共通、パース用)
 * --------------------------------------------------------- */
#define FLAGS_BATTERY_SHIFT    4U
#define FLAGS_BATTERY_MASK     (0x3U << FLAGS_BATTERY_SHIFT)
#define FLAGS_GET_BATTERY(f)   (((f) & FLAGS_BATTERY_MASK) >> FLAGS_BATTERY_SHIFT)


/* ---------------------------------------------------------
 * 電池電圧レンジ [mV]  (デフォルトは 1S LiPo / LIR2032 想定)
 *
 * 電池種別ごとの目安:
 *   LiPo/Li-ion 1S / LIR2032:  FULL=4200  EMPTY=3000  (default)
 *   CR2032 (一次):              FULL=3000  EMPTY=2000
 *   ML2032 (二次 Mn-Li):        FULL=3100  EMPTY=2500
 *   AA/AAA alkaline x2:         FULL=3200  EMPTY=1800
 *   AA/AAA alkaline x3:         FULL=4800  EMPTY=2700
 *
 * 変更するときはこの値を直接書き換えるだけ。参照: battery.c
 * --------------------------------------------------------- */
#define BAT_MV_FULL   4200U
#define BAT_MV_EMPTY  3000U


/* Battery ADC 測定周期 [秒] — 電源負荷を抑えるため長めに */
#define BATTERY_INTERVAL_SEC  60U


/* ---------------------------------------------------------
 * SD 無し時の RECORDING 挙動 (ビルド時選択)
 *   1 = log-only モード許可: SD 無しでも計測開始 (保存なし・UART ログのみ)。
 *       デバッグ用。SW=ON で slave 転送・LED は動くが SD には保存されない。
 *   0 = SD 必須: SD 無し/open 失敗なら buzzer で知らせ計測開始しない (READY 維持)。
 * build.ps1 -SdRequired で 0 に上書き可能。 */
#ifndef SD_LOG_ONLY_ALLOWED
#define SD_LOG_ONLY_ALLOWED  1
#endif


/* ---------------------------------------------------------
 * 静的検証
 * --------------------------------------------------------- */

/* 最大 6 ノード。送信タイミングに最も余裕がある値 (余裕 2500us) を上限とする。 */
_Static_assert(NUM_NODES >= 1 && NUM_NODES <= 6,
               "NUM_NODES must be 1..6 (timing-margin policy)");
_Static_assert(SAMPLE_COUNT_PER_EVENT == 5,
               "SAMPLE_COUNT_PER_EVENT must be 5");
_Static_assert(SLAVE_PACKET_SIZE == 64,
               "SLAVE_PACKET_SIZE must be 64");

/* PAwR タイミング収容チェック。SDC は「厳密に <」(マージン) を要求する。
 * 上限ぴったりは実行時に per_adv_set_param が -5 (-EIO) で失敗するため弾く。 */
_Static_assert(
    PAWR_RESPONSE_DELAY_US +
    PAWR_RESPONSE_SLOT_SPACING_US * NUM_NODES
    < PAWR_SUBEVENT_INTERVAL_US,
    "PAwR timing overflow: response slots don't fit in subevent interval");


/* ---------------------------------------------------------
 * 受信データ構造 (スレーブ送信パケットのパース用)
 *
 * Offset  Size  Field
 * 0       2     Event Counter (uint16, little-endian)
 * 2       1     Node ID (0..NUM_NODES-1)
 * 3       1     Flags
 * 4       60    IMUSample[5]
 * --------------------------------------------------------- */

typedef struct __attribute__((packed)) {
    int16_t gx, gy, gz;      /* Gyro raw */
    int16_t ax, ay, az;      /* Accel raw */
} imu_sample_t;

_Static_assert(sizeof(imu_sample_t) == IMU_SAMPLE_SIZE,
               "imu_sample_t size mismatch");

typedef struct __attribute__((packed)) {
    uint16_t     event_counter;
    uint8_t      node_id;
    uint8_t      flags;
    imu_sample_t samples[SAMPLE_COUNT_PER_EVENT];
} slave_packet_t;

_Static_assert(sizeof(slave_packet_t) == SLAVE_PACKET_SIZE,
               "slave_packet_t size mismatch");


/* ============================================================
 * SD カード保存フォーマット (396 B/event 固定)
 * ============================================================
 *
 * イベント全体レイアウト:
 *   [ Event Header (12 B) ][ Node Data × NODE_SLOT_MAX (384 B) ] = 396 B
 *
 * Node Data は常に NODE_SLOT_MAX (6) slot 分固定で書く (target_nodes に関わらず)。
 * 未応答 slot は Flags = NODE_FLAG_UNRESPONSIVE、IMUSample を
 * IMU_SAMPLE_INVALID_FILL で埋める。
 *
 * ---- 解析上の注意 ----
 * - event_counter / master_ts_us は各ファイル計測開始を 0 とする相対値
 *   (ec: 0,1,2,... 欠損は飛びで残る / ts: 0,10000,20000,... µs)。
 * - ファイル先頭の 1〜2 event は slave の warm-up (計測開始直後でまだ 5 サンプルが
 *   揃わず IMUSample がゼロ埋め)。「本物のゼロ値」ではないので解析時にスキップする。
 * - 欠損 (ec の飛び) は ~数% 発生し得る (2.4GHz 干渉)。単発 10ms が主で補間可能。
 * ============================================================ */

/* PAwR の Response Slot 数 (= 最大ノード数 6)。SD 保存フォーマットは常に
 * この数だけ書く (未使用/未応答 slot は unresponsive として書く)。 */
#define NODE_SLOT_MAX          6U

/* 未応答 slot 用 sentinel 値 */
#define NODE_FLAG_UNRESPONSIVE 0xFFU
#define IMU_SAMPLE_INVALID_FILL ((int16_t)0x8000)   /* INT16_MIN = -32768 */

/* Reserved 2 B (元 CRC16 領域、CRC 廃止で 0 固定) */
#define NODE_RESERVED_BYTES    2U

typedef struct __attribute__((packed)) {
    uint8_t      node_id;
    uint8_t      flags;
    imu_sample_t samples[SAMPLE_COUNT_PER_EVENT];
    uint8_t      reserved[NODE_RESERVED_BYTES];   /* 常に 0 */
} node_data_t;

_Static_assert(sizeof(node_data_t) == 64,
               "node_data_t must be 64 B");

typedef struct __attribute__((packed)) {
    uint16_t    event_counter;      /* 計測開始を 0 とする相対 event 番号 (欠損は飛びで残る) */
    uint64_t    master_ts_us;       /* 計測開始からの経過 µs (先頭=0, ~30µs 分解能) */
    uint16_t    received_bitmap;    /* bit N = slot N 受信済 */
    node_data_t nodes[NODE_SLOT_MAX];
} master_event_t;

#define EVENT_SIZE  sizeof(master_event_t)
_Static_assert(EVENT_SIZE == 396,
               "master_event_t must be 396 B");

#endif
