#ifndef BATTERY_H
#define BATTERY_H

/* Master 側電池電圧測定 (外部分圧 → AIN4/P0.28)。
 * 5 秒毎に main が battery_measure_update() を呼ぶ想定。 */

#include <stdint.h>

int      battery_init(void);
void     battery_measure_update(void);
uint16_t battery_get_mv(void);
uint8_t  battery_get_bucket(void);

#endif
