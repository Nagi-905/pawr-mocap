#ifndef GPIO_H
#define GPIO_H

/* SW 1 個 (P0.11) と LED 3 個 (P0.12/13/14) の初期化。
 * SW 押下は割り込みで検出し、state.c にトグル通知する。
 * LED は別スレッドで state を polling して表示。 */

#include <stdint.h>
#include <stdbool.h>

int  gpio_init(void);

/* battery 用: 低電圧警告フラグ (現状 buzzer 側でも参照される想定、
 * LED での警告は LED2 削除に伴い廃止) */
void gpio_low_battery_warn(bool warn);

/* SD 不調で計測を自動終了したときのアラーム LED (両 LED 高速点滅)。SW 押下で解除。 */
void gpio_sd_alert(bool on);

#endif
