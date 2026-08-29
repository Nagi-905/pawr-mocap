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
#include "mode.h"
#include "debug.h"

int main(void)
{
    dbg_init();
    clock_init();
    timer_init();
    gpio_init();

    /* 判定だけ先に取る。takeover は ble.c の LED 出力を止めるため。 */
    bool debug_entry = gpio_sw_pressed();
    if (debug_entry) {
        gpio_ui_takeover(true);
    }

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
    battery_init();

    if (buzzer_init() == 0) {
        buzzer_beep_boot();
    }

    /* BLE は選択の後。先に起こすと sync が張れ、選択中の slave が計測に参加する。 */
    if (debug_entry) {
        printk("Debug mode\n");
        int mode = mode_select();

        switch (mode) {
        case 0:  printk("mode 0: (unassigned)\n"); break;
        case 1:  printk("mode 1: (unassigned)\n"); break;
        case 2:  printk("mode 2: (unassigned)\n"); break;
        case 3:  printk("mode 3: (unassigned)\n"); break;
        default: break;
        }
    }

    ble_init();

    /* main は BATTERY_INTERVAL_SEC 毎に電池電圧測定するだけ。
     * IMU サンプリング (500Hz) は SPIM + PPI で hardware 駆動、
     * PAwR 送信は BLE stack から発火。 */
    while (1) {
        k_sleep(K_SECONDS(BATTERY_INTERVAL_SEC));
        battery_measure_update();
    }
}
