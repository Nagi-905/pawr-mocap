/* Master 側電池測定。低電圧 (bucket == 0) で GPIO 側に警告を投げる。 */

#include "battery.h"
#include "common.h"
#include "gpio.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/devicetree.h>

#define ADC_NODE     DT_PATH(zephyr_user)
static const struct adc_dt_spec adc_ch =
    ADC_DT_SPEC_GET_BY_IDX(ADC_NODE, 0);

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

    int32_t mv_at_pin = sample;
    err = adc_raw_to_millivolts_dt(&adc_ch, &mv_at_pin);
    if (err != 0) {
        printk("adc_raw_to_mv failed: %d\n", err);
        return;
    }

    uint16_t mv = (uint16_t)(mv_at_pin * DIVIDER_MULTIPLIER);
    last_mv = mv;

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

    /* 低電圧 (bucket 0) は gpio フラグと printk のみ (buzzer は鳴らさない) */
    gpio_low_battery_warn(bucket == 0);

    /* bucket 変化時 or 低電圧時のみ printk (UART 節約) */
    static uint8_t prev_bucket = 0xFF;
    if (bucket != prev_bucket || bucket == 0) {
        printk("Master battery: %u mV -> bucket %u%s\n",
               mv, bucket, bucket == 0 ? "  *** LOW ***" : "");
        prev_bucket = bucket;
    }
}


uint16_t battery_get_mv(void)
{
    return last_mv;
}

uint8_t battery_get_bucket(void)
{
    return last_bucket;
}
