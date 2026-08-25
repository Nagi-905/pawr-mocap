#ifndef GPIO_H
#define GPIO_H

/* SW 1 個と LED 2 個 (LED0=BLE OK, LED1=state) の初期化。
 * SW 押下は割り込みで検出し、state.c にトグル通知する。
 * LED は別スレッドで state を polling して表示。 */

#include <stdint.h>
#include <stdbool.h>

int  gpio_init(void);

/* battery 用: 低電圧警告フラグ。buzzer 側が参照する。 */
void gpio_low_battery_warn(bool warn);

/* SD 不調で計測を自動終了したときのアラーム LED (両 LED 高速点滅)。SW 押下で解除。 */
void gpio_sd_alert(bool on);

#endif
