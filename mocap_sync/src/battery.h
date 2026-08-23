#ifndef BATTERY_H
#define BATTERY_H

/* 電池電圧測定 (外部分圧 → AIN4/P0.28 → Zephyr ADC)。
 *
 * 使用フロー:
 *   battery_init()             起動時に 1 回
 *   battery_measure_update()   周期的に呼ぶ (5〜10 秒毎)
 *     → LED 表示 (gpio_battery_leds_set)
 *     → ble.c の flags 埋め込み用に battery_get_bucket() で値取得
 */

#include <stdint.h>

int   battery_init(void);

/* 1 回 ADC 測定 → LED 更新 + 内部キャッシュ更新 */
void  battery_measure_update(void);

/* 直近測定値 [mV] (電池電圧、分圧補正済み) */
uint16_t battery_get_mv(void);

/* 直近測定値をバケット 0..3 に量子化 (パケット Flags 用)
 *   0 = 0〜25%   1 = 25〜50%   2 = 50〜75%   3 = 75〜100% */
uint8_t  battery_get_bucket(void);

#endif
