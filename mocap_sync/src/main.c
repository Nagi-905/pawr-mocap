/* エントリポイント。各モジュールを順に初期化して BLE 待機に入る。 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/printk.h>

#include "clock.h"
#include "timer.h"
#include "gpio.h"
#include "spi.h"
#include "spim.h"
#include "ppi.h"
#include "LSM6DSV16X.h"
#include "ble.h"
#include "battery.h"
#include "buzzer.h"
#include "common.h"
#include "debug.h"

int main(void)
{
    dbg_init();
    clock_init();
    timer_init();
    gpio_init();

    spi_init();
    k_msleep(150);   /* LSM6DSV16X の t_boot < 35 ms 余裕 (AN5763 準拠) */

    if (lsm6dsv16x_init() != 0) {
        printk("!!! LSM6DSV16X init failed\n");
        while (1) { k_sleep(K_SECONDS(1)); }
    }

    spi_uninit();
    k_msleep(10);
    spim_init();
    ppi_init();
    ble_init();
    battery_init();

    if (buzzer_init() == 0) {
        buzzer_beep_boot();
    }

    /* main は BATTERY_INTERVAL_SEC 毎に電池電圧測定するだけ。
     * IMU サンプリング (500Hz) は SPIM + PPI で hardware 駆動、
     * PAwR 送信は BLE stack から発火。 */
    while (1) {
        k_sleep(K_SECONDS(BATTERY_INTERVAL_SEC));
        battery_measure_update();
    }
}
