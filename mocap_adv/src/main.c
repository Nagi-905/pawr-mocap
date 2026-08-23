/* エントリポイント。GPIO / state / BLE / battery を初期化し、
 * 以降は LED スレッド + BLE スレッドが動く。
 *
 * main の役割:
 *   - 1 秒毎の tick で state 依存の軽い処理を回す
 *   - Recording 中はコンパクトな受信サマリを 1 Hz で出す
 *   - Recording 中以外は BATTERY_INTERVAL_SEC 毎に SAADC 測定
 *     (Recording 中の SAADC は電源変動 / 割込負荷を避けるためスキップ) */

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "ble.h"
#include "battery.h"
#include "buzzer.h"
#include "common.h"
#include "event_queue.h"
#include "gpio.h"
#include "sd_writer.h"
#include "state.h"
#include "debug.h"

static void print_recording_summary(void)
{
    uint32_t total_rx = 0, total_miss = 0, total_skip = 0;
    for (uint8_t i = 0; i < NUM_NODES; i++) {
        total_rx   += ble_rx_count(i);
        total_miss += ble_rx_miss(i);
        total_skip += ble_rx_skip(i);
    }
    /* skip = ec 飛び (master が subevent を出せず periodic event をスキップ)。
     *        loss% = skip / (rx + skip)。drop = event_queue 溢れ (SD 保存前に破棄)。 */
    uint32_t denom = total_rx + total_skip;
    uint32_t loss_x10 = denom ? (total_skip * 1000U) / denom : 0;
    printk("[REC] rx=%u skip=%u (loss=%u.%u%%) miss=%u drop=%u\n",
           total_rx, total_skip, loss_x10 / 10U, loss_x10 % 10U,
           total_miss, event_queue_drop_count());
}

int main(void)
{
    printk("\n===== mocap_adv (PAwR Master) =====\n");
    printk("NUM_NODES = %u\n", NUM_NODES);

    dbg_init();
    state_init();

    int err = gpio_init();
    if (err != 0) {
        printk("gpio_init failed: %d\n", err);
    }

    /* buzzer は BLE より前に初期化する。SW 割込 (sw_thread) は gpio_init 直後から
     * 走るので、以降のどこで失敗して early-return しても buzzer_beep_* が
     * 未初期化 work を叩いて USAGE FAULT (PC=0) にならないようにするため。 */
    if (buzzer_init() == 0) {
        buzzer_beep_boot();
    }

    /* event_queue/writer は BLE 前に用意 (ISR が event_queue を叩くため)。
     * SD mount は writer スレッド (大スタック) で実行する。fs_mount を
     * 小スタックのスレッドで走らせると壊れた FAT でクラッシュするため。 */
    (void)event_queue_init();
    (void)sd_writer_init();
    if (sd_writer_mount() != 0) {
        printk("SD not available (proceeding without recording)\n");
    }

    err = ble_init();
    if (err != 0) {
        printk("ble_init failed: %d\n", err);
        buzzer_beep_error();   /* 起動失敗を音で通知 (buzzer は初期化済みで安全) */
        return 0;
    }

    err = battery_init();
    if (err != 0) {
        printk("battery_init failed: %d\n", err);
    } else {
        battery_measure_update();   /* 起動時に電池電圧を 1 回表示 */
    }

    uint32_t sec = 0;
    app_state_t prev_st = STATE_INIT;
    while (1) {
        k_sleep(K_SECONDS(1));
        sec++;

        app_state_t st = state_current();

        /* 計測中は UART を一切出さない (printk が response コールバックの
         * 進行を妨げて periodic event を skip させる可能性を排除)。
         * 統計は内部カウントし、終了時に 1 回だけサマリを出す。 */
        if (st == STATE_RECORDING) {
            /* SD 連続書込失敗 → 計測を自動終了 (アラーム通知)。 */
            if (sd_writer_should_abort()) {
                state_abort_recording();
            }
            prev_st = st;
            continue;
        }
        if (prev_st == STATE_RECORDING) {
            print_recording_summary();   /* 計測終了直後に 1 回 */
        }
        prev_st = st;

        /* BLE_OK / READY 中は BATTERY_INTERVAL_SEC 毎に SAADC */
        if ((sec % BATTERY_INTERVAL_SEC) == 0) {
            battery_measure_update();
        }
    }
    return 0;
}
