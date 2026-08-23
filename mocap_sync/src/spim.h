#ifndef SPIM_H
#define SPIM_H

/* 本番サンプリング用 SPIM (EasyDMA) とダブルバッファ管理。 */

#include <stdint.h>
#include <stddef.h>

int spim_init(void);
int spim_start_sample(void);
void spim_sync_to_ble(void);
const uint8_t *spim_get_completed_buffer(void);

/* 完成バッファから IMUSample[5] を dst[60] に連結でコピー。
 * 完成データが無ければ 0、成功なら 60 を返す。 */
int spim_copy_completed_samples(uint8_t *dst);

uint32_t spim_start_task_address_get(void);
uint32_t spim_end_event_address_get(void);

#endif
