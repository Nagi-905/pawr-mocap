/* 電池電圧測定 (Zephyr ADC ドライバ経由、AIN4 = P0.28)。
 * 分圧回路 (R1=R2=1MΩ) 前提: 入力電圧 = ADC 電圧 × 2。 */

#include "battery.h"
#include "common.h"
#include "debug.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/devicetree.h>

/* zephyr,user ノードの io-channels[0] を取得 */
#define ADC_NODE     DT_PATH(zephyr_user)
static const struct adc_dt_spec adc_ch =
    ADC_DT_SPEC_GET_BY_IDX(ADC_NODE, 0);

/* 分圧比の逆数: 実電圧 = ADC 電圧 × 2 (R1 = R2) */
#define DIVIDER_MULTIPLIER   2

/* BAT_MV_FULL / BAT_MV_EMPTY は common.h で定義 */

static uint16_t last_mv;
static uint8_t  last_bucket;


int battery_init(void)
{
    if (!adc_is_ready_dt(&adc_ch)) {
        printk("ADC not ready\n");
        return -ENODEV;
    }
    int err = adc_channel_setup_dt(&adc_ch);
    if (err != 0) {
        printk("ADC channel setup failed: %d\n", err);
        return err;
    }
    printk("Battery ADC initialized (AIN4, divider x%u)\n", DIVIDER_MULTIPLIER);
    return 0;
}


void battery_measure_update(void)
{
    int16_t sample = 0;
    struct adc_sequence seq = {
        .buffer      = &sample,
        .buffer_size = sizeof(sample),
    };

    int err = adc_sequence_init_dt(&adc_ch, &seq);
    if (err != 0) {
        printk("adc_sequence_init failed: %d\n", err);
        return;
    }

    err = adc_read(adc_ch.dev, &seq);
    if (err != 0) {
        printk("adc_read failed: %d\n", err);
        return;
    }

    /* raw → mV 変換 (adc_ref, gain, resolution 込み) */
    int32_t mv_at_pin = sample;
    err = adc_raw_to_millivolts_dt(&adc_ch, &mv_at_pin);
    if (err != 0) {
        printk("adc_raw_to_mv failed: %d\n", err);
        return;
    }

    uint16_t mv = (uint16_t)(mv_at_pin * DIVIDER_MULTIPLIER);
    last_mv = mv;

    /* バケット判定: 0..3
     *   [FULL - EMPTY] を 4 分割 */
    uint8_t bucket;
    if (mv >= BAT_MV_EMPTY + 3 * (BAT_MV_FULL - BAT_MV_EMPTY) / 4) {
        bucket = 3;
    } else if (mv >= BAT_MV_EMPTY + 2 * (BAT_MV_FULL - BAT_MV_EMPTY) / 4) {
        bucket = 2;
    } else if (mv >= BAT_MV_EMPTY + 1 * (BAT_MV_FULL - BAT_MV_EMPTY) / 4) {
        bucket = 1;
    } else {
        bucket = 0;
    }
    last_bucket = bucket;

    /* 表示は Master 側に集約 (packet flags bits 4-5 経由)。
     * Slave 側の battery LED は削除 (ピン節約)。 */
#if DBG_ENABLE
    static uint8_t prev_bucket = 0xFF;
    if (bucket != prev_bucket) {
        printk("Battery: %u mV -> bucket %u\n", mv, bucket);
        prev_bucket = bucket;
    }
#endif
}


uint16_t battery_get_mv(void)
{
    return last_mv;
}

uint8_t battery_get_bucket(void)
{
    return last_bucket;
}
