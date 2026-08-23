/* LSM6DSV16X (6軸 IMU) の初期化とレジスタアクセス。
 * spi.c のブロッキング API を使うので spi_init() 後・spi_uninit() 前に呼ぶ。 */

#include "LSM6DSV16X.h"
#include "spi.h"
#include "gpio.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>


static int reg_write8(uint8_t addr, uint8_t val)
{
    return spi_write(addr, &val, 1);
}

static int reg_read8(uint8_t addr, uint8_t *val)
{
    return spi_read(addr, val, 1);
}

static int reg_modify(uint8_t addr, uint8_t mask, uint8_t val)
{
    uint8_t cur;
    int err = reg_read8(addr, &cur);
    if (err != 0) {
        return err;
    }
    cur = (cur & ~mask) | (val & mask);
    return reg_write8(addr, cur);
}


int lsm6dsv16x_who_am_i(uint8_t *out)
{
    return reg_read8(LSM6DSV16X_WHO_AM_I, out);
}


/* CTRL3 SW_RESET = 1 → 全レジスタリセット。完了まで最大 50us。 */
static int lsm_sw_reset(void)
{
    int err = reg_write8(LSM6DSV16X_CTRL3, 0x01);
    if (err != 0) {
        return err;
    }
    uint32_t timeout_ms = 20;
    while (timeout_ms--) {
        uint8_t v;
        if (reg_read8(LSM6DSV16X_CTRL3, &v) == 0 && (v & 0x01) == 0) {
            return 0;
        }
        k_msleep(1);
    }
    printk("LSM6DSV16X: SW_RESET timeout\n");
    return -1;
}


/* CTRL1/2: bits[3:0]=ODR, bits[6:4]=OP_MODE (000=HighPerf)
 * CTRL8   : FS_XL at bits[1:0]
 * CTRL6   : FS_G  at bits[3:0] */

int lsm6dsv16x_set_xl(lsm_odr_t odr, lsm_xl_fs_t fs)
{
    int err = reg_write8(LSM6DSV16X_CTRL1, (uint8_t)odr & 0x0F);
    if (err != 0) {
        return err;
    }
    return reg_modify(LSM6DSV16X_CTRL8, 0x03, (uint8_t)fs);
}

int lsm6dsv16x_set_gy(lsm_odr_t odr, lsm_g_fs_t fs)
{
    int err = reg_write8(LSM6DSV16X_CTRL2, (uint8_t)odr & 0x0F);
    if (err != 0) {
        return err;
    }
    return reg_modify(LSM6DSV16X_CTRL6, 0x0F, (uint8_t)fs);
}


int lsm6dsv16x_init(void)
{
    int err;
    uint8_t val;

    /* CS Low を数 ms 保持し、SPI mode を chip に認識させる救済シーケンス。
     * (module 電源投入時に CS High で立ち上がり I2C mode 固定した chip 対策) */
    gpio_cs_low();
    k_msleep(2);
    gpio_cs_high();
    k_msleep(1);
    (void)reg_write8(LSM6DSV16X_CTRL3, 0x01);
    k_msleep(20);

    err = reg_read8(LSM6DSV16X_WHO_AM_I, &val);
    if (err != 0) {
        printk("LSM: WHO_AM_I read failed\n");
        return -1;
    }
    if (val != LSM6DSV16X_WHO_AM_I_VAL) {
        printk("LSM: WHO_AM_I mismatch 0x%02X (expect 0x70)\n", val);
        return -2;
    }
    printk("LSM6DSV16X detected (WHO_AM_I = 0x%02X)\n", val);

    err = lsm_sw_reset();
    if (err != 0) {
        return err;
    }

    /* CTRL3 = 0x44: BDU(bit6) + IF_INC(bit2)。※bit5/1 は reserved で 0 固定 */
    err = reg_write8(LSM6DSV16X_CTRL3, 0x44);
    if (err != 0) {
        return err;
    }

    /* IF_CFG = 0x01: I2C_I3C_disable(bit0)。SIM(bit2)=0 のまま 4-wire SPI */
    err = reg_write8(LSM6DSV16X_IF_CFG, 0x01);
    if (err != 0) {
        return err;
    }

    err = lsm6dsv16x_set_xl(LSM_ODR_1920HZ, LSM_XL_FS_8G);
    if (err != 0) {
        return err;
    }
    err = lsm6dsv16x_set_gy(LSM_ODR_1920HZ, LSM_G_FS_2000DPS);
    if (err != 0) {
        return err;
    }

    k_msleep(10);
    printk("LSM6DSV16X initialized (1920Hz, XL=+/-8g, G=+/-2000dps)\n");
    return 0;
}


/* nrfx_spi (legacy) は multi-byte read の 3B 目以降を落とすので、
 * init 時のみ 12 単発 read で 12B を組み立てる。本番 500Hz は spim.c 側。 */
int lsm6dsv16x_read_burst(uint8_t *rx12)
{
    for (int i = 0; i < 12; i++) {
        int err = spi_read(LSM6DSV16X_OUTX_L_G + i, &rx12[i], 1);
        if (err != 0) {
            return err;
        }
    }
    return 0;
}

int lsm6dsv16x_read_sample(lsm_sample_t *out)
{
    uint8_t buf[12];
    int err = lsm6dsv16x_read_burst(buf);
    if (err != 0) {
        return err;
    }
    out->gx = (int16_t)((buf[1]  << 8) | buf[0]);
    out->gy = (int16_t)((buf[3]  << 8) | buf[2]);
    out->gz = (int16_t)((buf[5]  << 8) | buf[4]);
    out->ax = (int16_t)((buf[7]  << 8) | buf[6]);
    out->ay = (int16_t)((buf[9]  << 8) | buf[8]);
    out->az = (int16_t)((buf[11] << 8) | buf[10]);
    return 0;
}
