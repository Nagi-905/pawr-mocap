/* LSM6DSV16X 初期化専用の nrfx_spi (legacy) 薄いラッパ。
 * SPIM と同一ピンなので spi_init → 設定 → spi_uninit → spim_init の順で使う。
 * CS は gpio.c 側で GPIOTE 経由制御 (nrfx 側は NRFX_SPI_PIN_NOT_USED)。 */

#include "spi.h"
#include "gpio.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <nrfx.h>
#include <nrfx_spi.h>

#define SPI_SCK_PIN   2
#define SPI_MOSI_PIN  3
#define SPI_MISO_PIN  4

static nrfx_spi_t spi = NRFX_SPI_INSTANCE(NRF_SPI0);
static volatile bool spi_transfer_done;

static void spi_handler(nrfx_spi_event_t const *p_event, void *p_context)
{
    ARG_UNUSED(p_context);
    if (p_event->type == NRFX_SPI_EVENT_DONE) {
        spi_transfer_done = true;
    }
}


int spi_init(void)
{
    nrfx_spi_config_t config =
        NRFX_SPI_DEFAULT_CONFIG(
            SPI_SCK_PIN,
            SPI_MOSI_PIN,
            SPI_MISO_PIN,
            NRFX_SPI_PIN_NOT_USED);

    config.mode      = NRF_SPI_MODE_3;      /* CPOL=1 CPHA=1 (LSM6DSV16X datasheet) */
    config.bit_order = NRF_SPI_BIT_ORDER_MSB_FIRST;
    config.frequency = NRF_SPI_FREQ_4M;

    int err = nrfx_spi_init(&spi, &config, spi_handler, NULL);
    if (err != 0) {
        printk("nrfx_spi_init failed: %d\n", err);
        return -1;
    }

    IRQ_CONNECT(SPI0_TWI0_IRQn, 4, nrfx_spi_irq_handler, &spi, 0);
    printk("SPI initialized\n");
    return 0;
}

void spi_uninit(void)
{
    nrfx_spi_uninit(&spi);
    printk("SPI uninitialized\n");
}


int spi_write(uint8_t addr, const uint8_t *data, size_t len)
{
    uint8_t tx_buf[1 + len];
    tx_buf[0] = addr;
    for (size_t i = 0; i < len; i++) {
        tx_buf[i + 1] = data[i];
    }

    nrfx_spi_xfer_desc_t xfer = NRFX_SPI_XFER_TX(tx_buf, sizeof(tx_buf));
    spi_transfer_done = false;
    gpio_cs_low();
    int err = nrfx_spi_xfer(&spi, &xfer, 0);
    if (err != 0) {
        printk("SPI write failed: %d\n", err);
        gpio_cs_high();
        return -1;
    }
    while (!spi_transfer_done) { k_yield(); }
    gpio_cs_high();
    return 0;
}


/* nrfx_spi の multi-byte read には 3 バイト目以降を落とす既知の癖 (DevZone
 * Q&A 42257) があるため、LSM6DSV16X init では len=1 の単発 read しか使わない
 * 前提の実装。連続 burst は spim.c (EasyDMA) 側で行う。 */
int spi_read(uint8_t addr, uint8_t *recv, size_t len)
{
    uint8_t tx_buf[1 + len];
    uint8_t rx_buf[1 + len];

    tx_buf[0] = addr | 0x80;   /* R/W = 1 */
    for (size_t i = 1; i < sizeof(tx_buf); i++) {
        tx_buf[i] = 0x00;
    }

    nrfx_spi_xfer_desc_t xfer =
        NRFX_SPI_XFER_TRX(tx_buf, sizeof(tx_buf), rx_buf, sizeof(rx_buf));

    spi_transfer_done = false;
    gpio_cs_low();
    int err = nrfx_spi_xfer(&spi, &xfer, 0);
    if (err != 0) {
        printk("SPI read failed: %d\n", err);
        gpio_cs_high();
        return -1;
    }
    while (!spi_transfer_done) { k_yield(); }
    gpio_cs_high();

    /* 先頭 1B はアドレス送信中のダミー (chip 側 SDO 未駆動)、捨てる */
    for (size_t i = 0; i < len; i++) {
        recv[i] = rx_buf[i + 1];
    }
    return 0;
}
