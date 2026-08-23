#ifndef BUZZER_H
#define BUZZER_H

/* PWM ブザー (P0.18 via PWM0)。boot / sync 確立を音で通知。
 * パターンは work queue 経由で非同期再生。 */

int  buzzer_init(void);

void buzzer_beep_boot(void);      /* 起動完了 */
void buzzer_beep_sync(void);      /* PAwR sync 確立 (Master と繋がった) */

#endif
