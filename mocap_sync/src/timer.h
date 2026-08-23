#ifndef TIMER_H
#define TIMER_H

/* センシング周期タイマ (TIMER1/2) と PPI 用アドレス公開。
 * 実際のイベント配線は ppi.c が担当する。 */

#include <stdint.h>
#include <nrfx_timer.h>

/* TIMER1を初期化して開始 */
void timer_init(void);

nrfx_timer_t *timer1_instance(void);
nrfx_timer_t *timer2_instance(void);

/* COMPARE0 EVENTアドレス取得 */
uint32_t timer1_compare0_event_address_get(void);
/* COMPARE1 EVENTアドレス取得 */
uint32_t timer1_compare1_event_address_get(void);
/* COMPARE2 EVENTアドレス取得 */
uint32_t timer1_compare2_event_address_get(void);
/* TIMER1_STOP TASKアドレス取得 */
uint32_t timer1_stop_task_address_get(void);

/* TIMER2_eventアドレス取得 */
uint32_t timer2_compare0_event_address_get(void);
/* TIMER2_taskアドレス取得 */
uint32_t timer2_count_task_address_get(void);

/* BLE通知を基準にTIMERを再同期 */
void timer_sync_to_ble(void);
void timer_stop(void);

/* 現在のTIMERカウント値を取得 */
uint32_t timer_get_count(void);

#endif