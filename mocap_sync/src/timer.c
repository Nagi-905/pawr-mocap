/* TIMER1 = センシング周期タイマ (1 µs 分解能, 2 ms 毎に CS/SPIM/CLEAR)、
 * TIMER2 = カウンタモード (5 サンプル到達で TIMER1 停止)。
 * BLE 受信毎に timer_sync_to_ble() で両者を 0 から再スタートする。 */

#include "gpio.h"
#include "timer.h"
#include "spim.h"
#include "common.h"
#include "debug.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>


#define TIMER_FREQUENCY_HZ      1000000UL    // TIMER周波数 1Mhz (1 tick = 1 us)
#define SAMPLE_PERIOD_US        (TIMER_FREQUENCY_HZ / SAMPLE_RATE_HZ) // 2000 us
#define CS_LOW_DELAY_US         1UL          // 最初のCOMPARE0イベント
#define SPIM_START__DELAY_US    2UL          // COMPARE1イベント
#define SAMPLE_COUNT_MAX        SAMPLE_COUNT_PER_EVENT   // TIMER2 CC0 = 5

static nrfx_timer_t timer1 = NRFX_TIMER_INSTANCE(NRF_TIMER1);
static nrfx_timer_t timer2 = NRFX_TIMER_INSTANCE(NRF_TIMER2);

static uint32_t timer_count = 0;

/*
 * TIMER割り込み
 *
 * 実際のCS制御やSPIM開始はPPIで行う。
 * ここでは動作確認用にLEDをトグルする。
 */
static void timer_handler(nrf_timer_event_t event_type, void *p_context)
{
    switch (event_type)
    {
        case NRF_TIMER_EVENT_COMPARE0:
            timer_count++;
            break;
        
        case NRF_TIMER_EVENT_COMPARE1:
            spim_start_sample();
            DBG_MARK_TIMER_CC1();
            break;

        case NRF_TIMER_EVENT_COMPARE2:
            /* デバッグ hook (以前は led_toggle していたが gpio.c から削除) */
            break;
        
        default:
            break;
    }
}

void timer_init(void)
{
    //------------------------------------------
    // TIMER1
    //------------------------------------------
    nrfx_timer_config_t timer1_config = NRFX_TIMER_DEFAULT_CONFIG(1000000);
    timer1_config.bit_width = NRF_TIMER_BIT_WIDTH_32;  

    int err_code = nrfx_timer_init(&timer1, &timer1_config, timer_handler);
    if (err_code != 0) { /* SUCCESS(0) */
       printk("nrfx_timer_init failed with: %d\n", err_code);
       return;
   }

    // 最初のCOMPARE
    // BLE同期後に1 usでイベントを発生させる。
    uint32_t cs_low_ticks = nrfx_timer_us_to_ticks(&timer1, CS_LOW_DELAY_US);
    // SPIM用のCOMPARE
    uint32_t spim_start_ticks = nrfx_timer_us_to_ticks(&timer1, SPIM_START__DELAY_US);
    // TIMER_CLEAR用のCOMPARE
    uint32_t timer_clear_ticks = nrfx_timer_us_to_ticks(&timer1, SAMPLE_PERIOD_US);
    
    // debug用に全部IRQ=true

    // BLE同期後 0us => 1us
    // CS_LOWを発生させる、CLEARはしない
    nrfx_timer_extended_compare(
        &timer1,
        NRF_TIMER_CC_CHANNEL0,
        cs_low_ticks,
        0,
        true);  // IRQ=false

    // SPIM STARTを発生させる, CLEARはしない
    nrfx_timer_extended_compare(
        &timer1,
        NRF_TIMER_CC_CHANNEL1,
        spim_start_ticks,
        0,
        true); // IRQ=true

    // TIMER_CLEAR を発生させる
    nrfx_timer_extended_compare(
        &timer1,
        NRF_TIMER_CC_CHANNEL2,
        timer_clear_ticks,
        NRF_TIMER_SHORT_COMPARE2_CLEAR_MASK,
        true);  // IRQ=false

    /* TIMER1 IRQをZephyrに接続 */
    IRQ_CONNECT(
        TIMER1_IRQn,
        5,
        nrfx_timer_irq_handler,
        &timer1,
        0);

    //------------------------------------------
    // TIMER2 (counter mode)
    //------------------------------------------
    nrfx_timer_config_t timer2_config = NRFX_TIMER_DEFAULT_CONFIG(1000000);
    timer2_config.bit_width = NRF_TIMER_BIT_WIDTH_32;  
    timer2_config.mode = NRF_TIMER_MODE_COUNTER;  

    err_code = nrfx_timer_init(&timer2, &timer2_config, timer_handler);
    if (err_code != 0) { /* SUCCESS(0) */
       printk("nrfx_timer_init failed with: %d\n", err_code);
       return;
    }

    // TIMER_CLEAR を発生させる
    nrfx_timer_extended_compare(
        &timer2,
        NRF_TIMER_CC_CHANNEL0,
        SAMPLE_COUNT_MAX,
        0,
        true); // IRQ=true (CC0 一致で timer_handler 発火)

    /* TIMER2 IRQ を Zephyr に接続。これがないと CC0 IRQ 発火時に
     * Unhandled IRQn: 10 (TIMER2) で HardFault になる */
    IRQ_CONNECT(
        TIMER2_IRQn,
        5,
        nrfx_timer_irq_handler,
        &timer2,
        0);

    // 初期状態は停止
    nrfx_timer_disable(&timer1);
    nrfx_timer_disable(&timer2);
}


// TIMERインスタンス取得
// PPI設定などから使用する。
nrfx_timer_t *timer1_instance(void)
{
    return &timer1;
}

nrfx_timer_t *timer2_instance(void)
{
    return &timer2;
}

// TIMER1 COMPARE0 EVENT
// PPI: CS LOW
uint32_t timer1_compare0_event_address_get(void)
{
    return nrfx_timer_compare_event_address_get(
        &timer1,
        NRF_TIMER_CC_CHANNEL0
    );
}

// TIMER1 COMPARE1 EVENT
// PPI: SPIM START
uint32_t timer1_compare1_event_address_get(void)
{
    return nrfx_timer_compare_event_address_get(
        &timer1,
        NRF_TIMER_CC_CHANNEL1
    );
}

// TIMER1 COMPARE2 EVENT
// PPI: TIMER2 COUNT
uint32_t timer1_compare2_event_address_get(void)
{
    return nrfx_timer_compare_event_address_get(
        &timer1,
        NRF_TIMER_CC_CHANNEL2
    );
}

// TIMER1 STOP TASK
// PPI: TIMER2 CC0 -> TIMER1 STOP
uint32_t timer1_stop_task_address_get(void)
{
    return nrfx_timer_task_address_get(
        &timer1,
        NRF_TIMER_TASK_STOP
    );
}

// TIMER2 COMPARE0 EVENT
// PPI: TIMER1 STOP
uint32_t timer2_compare0_event_address_get(void)
{
    return nrfx_timer_compare_event_address_get(
        &timer2,
        NRF_TIMER_CC_CHANNEL0
    );
}

// TIMER2 COUNT TASK
// PPI: SPIM_END -> TIMER2 COUNT
uint32_t timer2_count_task_address_get(void)
{
    return nrfx_timer_task_address_get(
        &timer2,
        NRF_TIMER_TASK_COUNT
    );
}


// TIMER を停止するだけ (サイクル境界の finalize を race なく行うため)。
void timer_stop(void)
{
    nrfx_timer_disable(&timer1);
    nrfx_timer_disable(&timer2);
}

 // BLE通知を基準にTIMERを同期する。
void timer_sync_to_ble(void)
{
    // TIMER停止
    nrfx_timer_disable(&timer1);
    nrfx_timer_disable(&timer2);

    // TIMERカウンタを0にする
    nrfx_timer_clear(&timer1);
    nrfx_timer_clear(&timer2);
    
    // デバッグ用カウンタもリセット
    timer_count = 0;

    // TIMER開始
    nrfx_timer_enable(&timer2);
    nrfx_timer_enable(&timer1);
}
