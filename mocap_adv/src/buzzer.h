#ifndef BUZZER_H
#define BUZZER_H

/* PWM ブザー (P0.18 via PWM0)。イベント種別で音色を分ける。
 * パターンは work queue 経由で非同期再生 (呼出側をブロックしない)。 */

#include <stdint.h>

int  buzzer_init(void);

/* パターン API — 呼び出すと後で work queue 上で再生される。
 * 再生中に別パターンを呼ぶと直前の再生は中断される。 */

void buzzer_beep_boot(void);        /* 起動完了 */
void buzzer_beep_short(void);       /* 700Hz 50 ms (po)、モードセレクト操作 */
void buzzer_beep_long(void);        /* 900->700Hz 計 200 ms (po-pi)、モードセレクト確定 */
void buzzer_beep_ready(void);       /* 全ノード Ready 到達 */
void buzzer_beep_rec_start(void);   /* Recording 開始 */
void buzzer_beep_rec_stop(void);    /* Recording 停止 (log-only: 保存なし) */
void buzzer_beep_saved(void);       /* SD へ保存完了 (f_sync/close OK, 抜去可) */
void buzzer_beep_rec_abort(void);   /* SD 不調で計測を自動終了 */
void buzzer_beep_low_batt(void);    /* 電池低下警告 */
void buzzer_beep_error(void);       /* SD 書込エラーなど */

#endif
