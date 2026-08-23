/* 計測状態管理。onboard 進捗と SW 入力から遷移を決める。
 *
 *   INIT --(BLE OK)--> BLE_OK --(onboard >= target)--> READY
 *                                                    <--
 *   READY --(SW press)--> RECORDING --(SW press)--> READY
 *
 * onboard 数が target を下回っても Recording 中は継続 (欠落 slot は miss で記録)。 */

#include "state.h"
#include "ble.h"
#include "buzzer.h"
#include "common.h"
#include "gpio.h"
#include "sd_writer.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

static app_state_t cur_state   = STATE_INIT;
static uint8_t     target      = NUM_NODES;   /* Ready 判定閾値 */
static uint8_t     onboarded   = 0;
static bool        ble_ok      = false;
static bool        aborting    = false;       /* SD 不調による自動終了中フラグ */
static bool        alert_active = false;      /* SD アラーム表示中 (LED点滅) */

/* Auto-target: onboarded が AUTO_TARGET_IDLE_SEC 秒変化しなければ
 * target = onboarded として READY に入る。
 * 運用制約: Master は最後に電源投入する (全スレーブが Adv 出しているタイミング)。 */
#define AUTO_TARGET_IDLE_SEC  5U
static struct k_work_delayable auto_target_work;

static void transition(app_state_t next)
{
    if (next == cur_state) {
        return;
    }
    app_state_t prev = cur_state;
    printk("[STATE] %d -> %d\n", prev, next);
    cur_state = next;

    /* ブザー通知 + SD セッション制御 */
    if (next == STATE_READY && prev != STATE_RECORDING) {
        /* target 到達で Ready へ入った瞬間 */
        buzzer_beep_ready();
    } else if (next == STATE_RECORDING) {
        /* 計測中は re-onboard スキャンを止めて PAwR の無線を確保 (欠損低減)。 */
        ble_set_scan_suspended(true);
        ble_reset_stats();   /* このセッションの rx/miss/skip をクリア */
        /* SD セッション開始を試みる。挙動は SD_LOG_ONLY_ALLOWED (common.h) で選択。 */
        int err = sd_writer_start_session();
        if (err != 0) {
#if SD_LOG_ONLY_ALLOWED
            /* log-only モード: SD 無しでも RECORDING 継続 (保存なし)。 */
            printk("[STATE] SD unavailable (%d): recording without SD save (log-only)\n", err);
            buzzer_beep_rec_start();
#else
            /* SD 必須モード: buzzer で知らせ計測開始しない (READY へ差し戻し)。 */
            printk("[STATE] SD unavailable (%d): recording aborted (SD required)\n", err);
            buzzer_beep_error();
            cur_state = prev;
            ble_set_scan_suspended(false);   /* 計測しないのでスキャン再開 */
#endif
        } else {
            buzzer_beep_rec_start();
        }
    } else if (prev == STATE_RECORDING && next == STATE_READY) {
        /* 計測終了 → スキャン再開 (次の onboard/再 onboard に備える) */
        ble_set_scan_suspended(false);
        /* 停止 → f_sync/close まで実行し、結果で鳴らし分ける。
         * 実運用は UART を見られないので「保存完了」を音で必ず通知する。 */
        int rc = sd_writer_stop_session();
        if (aborting) {
            buzzer_beep_rec_abort(); /* SD 不調で自動終了 (LED も点滅継続) */
            aborting = false;
        } else if (rc == SD_STOP_SAVED) {
            buzzer_beep_saved();     /* SD へ確実保存 = microSD 抜去可 */
        } else if (rc == SD_STOP_NO_SESSION) {
            buzzer_beep_rec_stop();  /* log-only: 保存対象なし */
        } else {
            /* 保存失敗 (close エラー/タイムアウト)。error 音 + LED アラーム
             * (SW 押下まで点滅) で「保存されていない」ことを持続的に知らせる。 */
            buzzer_beep_error();
            gpio_sd_alert(true);
            alert_active = true;
        }
    }
}

static void evaluate(void)
{
    if (!ble_ok) {
        transition(STATE_INIT);
        return;
    }
    /* Recording 中は onboarded 変動でも維持 (SW でしか抜けない) */
    if (cur_state == STATE_RECORDING) {
        return;
    }
    if (onboarded >= target && target > 0) {
        transition(STATE_READY);
    } else {
        transition(STATE_BLE_OK);
    }
}


static void auto_target_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    /* 一定時間 onboard が増えず、まだ target に達していない → target を下げる */
    if (onboarded > 0 && onboarded < target) {
        target = onboarded;
        printk("[STATE] auto-target = %u (idle %us)\n",
               target, AUTO_TARGET_IDLE_SEC);
        evaluate();
    }
}

void state_init(void)
{
    cur_state = STATE_INIT;
    ble_ok    = false;
    onboarded = 0;
    target    = NUM_NODES;
    k_work_init_delayable(&auto_target_work, auto_target_handler);
}

void state_notify_ble_ok(void)
{
    ble_ok = true;
    evaluate();
}

void state_notify_onboarded_count(uint8_t count)
{
    onboarded = count;
    /* まだ target に届いていない: idle タイマ再起動 (これ以上増えなければ auto 確定) */
    if (count > 0 && count < target) {
        k_work_reschedule(&auto_target_work, K_SECONDS(AUTO_TARGET_IDLE_SEC));
    }
    evaluate();
}

void state_abort_recording(void)
{
    /* SD 不調で計測を自動終了。RECORDING のときだけ READY へ落とし、
     * 専用アラーム (buzzer + LED 点滅) で知らせる。LED は SW 押下まで継続。 */
    if (cur_state != STATE_RECORDING) {
        return;
    }
    printk("[STATE] recording aborted (SD failure)\n");
    aborting = true;
    transition(STATE_READY);
    gpio_sd_alert(true);
    alert_active = true;
}

void state_notify_sw_press(void)
{
    /* アラーム点滅中は最初の SW 押下で解除のみ (誤って計測開始しないため)。
     * 次の押下から通常トグル。 */
    if (alert_active) {
        alert_active = false;
        gpio_sd_alert(false);
        printk("[STATE] alert cleared (SW)\n");
        return;
    }

    /* Ready ↔ Recording トグル。それ以外は無視 + error 音で通知。 */
    if (cur_state == STATE_READY) {
        transition(STATE_RECORDING);
    } else if (cur_state == STATE_RECORDING) {
        transition(STATE_READY);
    } else {
        printk("[STATE] SW press ignored in state %d\n", cur_state);
        buzzer_beep_error();
    }
}

void state_set_target(uint8_t new_target)
{
    if (new_target < 1 || new_target > NUM_NODES) {
        return;
    }
    target = new_target;
    printk("[STATE] target = %u\n", target);
    evaluate();
}

uint8_t state_get_target(void)
{
    return target;
}

app_state_t state_current(void)
{
    return cur_state;
}
