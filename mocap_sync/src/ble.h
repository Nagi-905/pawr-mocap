#ifndef BLE_H
#define BLE_H

/* PAwR スレーブ (Responder) の外部 API。詳細は ble.c 冒頭コメント参照。 */

#include <stddef.h>
#include <stdint.h>

int ble_init(void);

/*
 * 現在のPAwR同期状態
 */
int ble_is_synced(void);

/*
 * 次回PAwR Response用データを設定する。
 *
 * 5回分のセンサーデータが入ったバッファを指定する。
 */
int ble_set_response_data(
    const uint8_t *data,
    size_t len);

#endif