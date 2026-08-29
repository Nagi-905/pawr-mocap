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
#include "mode.h"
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
    /* skip = ec 飛び。loss% = skip / (rx + skip)。drop = event_queue 溢れ。 */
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

    /* SW 割込は gpio_init 直後から走るので、以降で early-return しても
     * buzzer_beep_* が未初期化 work を叩かないよう BLE より前に初期化する。 */
    if (buzzer_init() == 0) {
        buzzer_beep_boot();
    }

    /* 判定だけ先に取る。takeover は init 中の SW 押下で計測が始まらないように。 */
    bool debug_entry = gpio_sw_pressed();
    if (debug_entry) {
        gpio_ui_takeover(true);
    }

    /* event_queue/writer は BLE 前に用意 (ISR が event_queue を叩くため)。
     * SD mount は writer スレッド (大スタック) で実行する (小スタックだと
     * 壊れた FAT の処理でクラッシュする)。 */
    (void)event_queue_init();
    (void)sd_writer_init();
    if (sd_writer_mount() != 0) {
        printk("SD not available (proceeding without recording)\n");
    }

    err = battery_init();
    if (err != 0) {
        printk("battery_init failed: %d\n", err);
    } else {
        battery_measure_update();
    }

    /* BLE は選択の後。先に起こすと onboard が進んで選択中に READY 音が鳴る。 */
    if (debug_entry) {
        printk("Debug mode\n");
        int mode = mode_select();

        switch (mode) {
        case 0:  printk("mode 0: (unassigned)\n"); break;
        case 1:  printk("mode 1: (unassigned)\n"); break;
        case 2:  printk("mode 2: (unassigned)\n"); break;
        case 3:  printk("mode 3: (unassigned)\n"); break;
        default: break;
        }
    }

    err = ble_init();
    if (err != 0) {
        printk("ble_init failed: %d\n", err);
        buzzer_beep_error();
        return 0;
    }

    uint32_t sec = 0;
    app_state_t prev_st = STATE_INIT;
    while (1) {
        k_sleep(K_SECONDS(1));
        sec++;

        app_state_t st = state_current();

        /* 計測中は UART を出さない (printk が response コールバックを塞ぎ
         * periodic event を skip させるため)。統計は内部カウントし終了時に1回。 */
        if (st == STATE_RECORDING) {
            if (sd_writer_should_abort()) {
                state_abort_recording();
            }
            prev_st = st;
            continue;
        }
        if (prev_st == STATE_RECORDING) {
            print_recording_summary();
        }
        prev_st = st;

        if ((sec % BATTERY_INTERVAL_SEC) == 0) {
            battery_measure_update();
        }
    }
    return 0;
}
