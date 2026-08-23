#ifndef BLE_H
#define BLE_H

/* PAwR Master の起動 API。詳細は ble.c 冒頭コメント参照。 */

#include <stdbool.h>
#include <stdint.h>

int ble_init(void);

/* 計測中の re-onboard スキャン抑止。RECORDING 開始で true、終了で false。
 * スキャンが PAwR subevent 送出を妨げて起きる ec 飛び (欠損) を防ぐ。 */
void ble_set_scan_suspended(bool suspend);

/* 統計取得 (デバッグ用) — 各 slot からの受信カウント。 */
uint32_t ble_rx_count(uint8_t slot);
uint32_t ble_rx_miss(uint8_t slot);
/* ec 飛び (periodic event skip) の累積。ホットパス printk 無しの欠損指標。 */
uint32_t ble_rx_skip(uint8_t slot);
/* 計測開始時に rx/miss/skip をクリア (state.c から呼ぶ)。 */
void     ble_reset_stats(void);

#endif
