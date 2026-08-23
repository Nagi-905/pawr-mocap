#ifndef STATE_H
#define STATE_H

/* 計測状態の管理。SW / BLE 側から呼ばれ、LED スレッドが表示に反映する。 */

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    STATE_INIT      = 0,   /* 起動直後、BLE 未初期化 */
    STATE_BLE_OK    = 1,   /* BLE 初期化完了、onboard 中 */
    STATE_READY     = 2,   /* target_nodes 揃った、計測待機 */
    STATE_RECORDING = 3,   /* SW 押下、SD 書込中 */
} app_state_t;

void        state_init(void);

/* 遷移トリガ */
void        state_notify_ble_ok(void);
void        state_notify_onboarded_count(uint8_t count);   /* onboard 済み台数 */
void        state_notify_sw_press(void);                    /* SW トグル要求 */
void        state_abort_recording(void);                    /* SD 不調で計測自動終了 */

/* Ready 判定閾値 (デフォルト NUM_NODES、AUTO_TARGET_IDLE_SEC で自動下方修正) */
void        state_set_target(uint8_t target);
uint8_t     state_get_target(void);

app_state_t state_current(void);

#endif
