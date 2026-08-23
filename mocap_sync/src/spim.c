/* 本番サンプリング用 SPIM (EasyDMA、ダブルバッファ)。
 * TIMER1 CC1 IRQ → spim_start_sample() で 2 ms 毎に 1 sample、
 * CS Low/High と TIMER2 count は PPI 経由でハードが叩く。 */

#include "spim.h"
#include "common.h"
#include "debug.h"
#include "gpio.h"

#include <string.h>

#include <nrfx_spim.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/irq.h>

#define SPI_SCK_PIN   2
#define SPI_MOSI_PIN  3
#define SPI_MISO_PIN  4

/* 1 sample = LSM6DSV16X から 12B burst read (Gyro XYZ + Accel XYZ)。
 * RX 先頭 1B はアドレス送信中のダミーで、残り 12B が実データ。 */
#define SPIM_SAMPLE_COUNT   SAMPLE_COUNT_PER_EVENT
#define SPIM_RX_SIZE        (1U + IMU_SAMPLE_SIZE)   /* 13 */
#define SPIM_TX_SIZE        1U
#define SPIM_RX_DATA_OFFSET 1U

static nrfx_spim_t spim = NRFX_SPIM_INSTANCE(NRF_SPIM1);

/* [active][sample][byte]。pawr_recv で A/B 切替 */
static uint8_t rx_buffer[2][SPIM_SAMPLE_COUNT][SPIM_RX_SIZE];
static uint8_t tx_buffer[SPIM_SAMPLE_COUNT][SPIM_TX_SIZE];

static volatile uint8_t active_buffer = 0;
static volatile uint8_t sample_index  = 0;
static volatile uint8_t completed_buffer = 0;
static volatile bool    buffer_ready  = false;


static void spim_snapshot_completed(void);

static void sensor_make_read_command(uint8_t *tx, size_t *tx_len)
{
    tx[0] = 0x22 | 0x80;   /* OUTX_L_G 以降を burst read */
    *tx_len = 1;
}

static void spim_handler(nrfx_spim_event_t const *p_event, void *p_context)
{
    ARG_UNUSED(p_context);
    if (p_event->type != NRFX_SPIM_EVENT_DONE) {
        return;
    }
    /* CS High を CPU で駆動 (PPI CS 制御が実機で効かなかったため)。
     * TIMER2.COUNT は PPI が実行。 */
    gpio_cs_high();
    DBG_MARK_SPIM_DONE();
}


int spim_init(void)
{
    nrfx_spim_config_t config =
        NRFX_SPIM_DEFAULT_CONFIG(
            SPI_SCK_PIN,
            SPI_MOSI_PIN,
            SPI_MISO_PIN,
            NRF_SPIM_PIN_NOT_CONNECTED);   /* CS は gpio.c 側で GPIOTE 制御 */

    config.frequency = 8000000;              /* 8 MHz (nRF52832 SPIM max) */
    config.mode      = NRF_SPIM_MODE_3;      /* CPOL=1 CPHA=1 (LSM6DSV16X datasheet) */
    config.bit_order = NRF_SPIM_BIT_ORDER_MSB_FIRST;
    config.orc       = 0x00;

    int err = nrfx_spim_init(&spim, &config, spim_handler, NULL);
    if (err != 0) {
        printk("SPIM init failed: %d\n", err);
        return err;
    }

    /* Zephyr の SPI ドライバは DT status=disabled で未起動なので、
     * nrfx 直接使用時は IRQ_CONNECT が必要。優先度 5 = TIMER1 と同じ。 */
    IRQ_CONNECT(
        SPIM1_SPIS1_TWIM1_TWIS1_SPI1_TWI1_IRQn,
        5,
        nrfx_spim_irq_handler,
        &spim,
        0);

    memset(rx_buffer, 0, sizeof(rx_buffer));
    memset(tx_buffer, 0, sizeof(tx_buffer));

    printk("SPIM initialized\n");
    return 0;
}


int spim_start_sample(void)
{
    if (sample_index >= SPIM_SAMPLE_COUNT) {
        return -1;
    }

    uint8_t *rx = rx_buffer[active_buffer][sample_index];
    uint8_t *tx = tx_buffer[sample_index];
    size_t tx_len = 0;
    sensor_make_read_command(tx, &tx_len);

    nrfx_spim_xfer_desc_t xfer =
        NRFX_SPIM_XFER_TRX(tx, tx_len, rx, SPIM_RX_SIZE);

    /* CS Low を CPU で駆動 (PPI CS 制御が実機で効かなかったため)。
     * CS High は spim_handler (SPIM DONE) で戻す。 */
    gpio_cs_low();

    int err = nrfx_spim_xfer(&spim, &xfer, 0);
    if (err != 0) {
        gpio_cs_high();
        return err;
    }
    sample_index++;
    return 0;
}


void spim_sync_to_ble(void)
{
    if (sample_index >= SPIM_SAMPLE_COUNT) {
        completed_buffer = active_buffer;
        buffer_ready = true;
        spim_snapshot_completed();   /* 完成サンプルを last_good へ確定 */
    }
    active_buffer ^= 1;
    sample_index = 0;
}


const uint8_t *spim_get_completed_buffer(void)
{
    if (!buffer_ready) {
        return NULL;
    }
    buffer_ready = false;
    return &rx_buffer[completed_buffer][0][0];
}


/* 直近に完成した 5 サンプル (60B, ダミー除去済) のスナップショット。
 * spim_sync_to_ble がサイクル完成 (idx>=5) 時に更新する。double-buffer の
 * swap ハザードを避けるため専用領域に確定コピーしておく。 */
static uint8_t spim_last_good[IMU_SAMPLE_SIZE * SPIM_SAMPLE_COUNT];
static bool    spim_have_good;

/* 完成バッファ (rx_buffer[completed]) の 5 サンプルを spim_last_good へ確定。
 * 各行は [dummy(1B) | data(12B)] なのでダミーをスキップ。 */
static void spim_snapshot_completed(void)
{
    for (uint32_t i = 0; i < SPIM_SAMPLE_COUNT; i++) {
        memcpy(spim_last_good + i * IMU_SAMPLE_SIZE,
               &rx_buffer[completed_buffer][i][SPIM_RX_DATA_OFFSET],
               IMU_SAMPLE_SIZE);
    }
    spim_have_good = true;
}

/* 直近完成サンプルを dst[60] へ。前サイクルが未達でも直近 good を返す
 * (ゼロ埋め回避)。起動直後まだ一度も完成していなければ 0。 */
int spim_copy_completed_samples(uint8_t *dst)
{
    if (!spim_have_good) {
        return 0;
    }
    memcpy(dst, spim_last_good, sizeof(spim_last_good));
    return (int)sizeof(spim_last_good);
}


uint32_t spim_start_task_address_get(void)
{
    return nrfx_spim_start_task_address_get(&spim);
}

uint32_t spim_end_event_address_get(void)
{
    return nrfx_spim_end_event_address_get(&spim);
}
