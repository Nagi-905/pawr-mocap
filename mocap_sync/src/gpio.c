/* LED (Sync) と CS ピン (GPIOTE SET/CLR タスク) の初期化・制御。
 * CS の SET/CLR タスクアドレスは ppi.c に渡してハードで叩かせる。 */

#include "gpio.h"

#include <nrfx_gpiote.h>
#include <hal/nrf_gpio.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>


#define CS_PIN 5
#define LED_SYNC_NODE   DT_ALIAS(led0)
#define LED_REC_NODE    DT_ALIAS(led1)

static nrfx_gpiote_t gpiote = NRFX_GPIOTE_INSTANCE(NRF_GPIOTE0);
static const struct gpio_dt_spec led_sync = GPIO_DT_SPEC_GET(LED_SYNC_NODE, gpios);
static const struct gpio_dt_spec led_rec  = GPIO_DT_SPEC_GET(LED_REC_NODE, gpios);
static const struct gpio_dt_spec sw_mode  = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

/* mode_select() 中は LED を mode.c に明け渡す (setter 側で弾く)。 */
static volatile bool ui_takeover;


/* PRE_KERNEL_1 で CS を早期に Low 出力し、chip の POR 時点で SPI mode を確定させる。
 * これが無いと Zephyr 起動中の CS floating で I2C mode に固定される個体がある。 */
static int cs_early_low(void)
{
    nrf_gpio_pin_clear(CS_PIN);
    nrf_gpio_cfg_output(CS_PIN);
    return 0;
}
SYS_INIT(cs_early_low, PRE_KERNEL_1, 0);


int gpio_init(void)
{
    int err;

    if (!gpio_is_ready_dt(&led_sync)) {
        return -ENODEV;
    }
    err = gpio_pin_configure_dt(&led_sync, GPIO_OUTPUT_INACTIVE);
    if (err != 0) {
        return err;
    }

    if (gpio_is_ready_dt(&led_rec)) {
        err = gpio_pin_configure_dt(&led_rec, GPIO_OUTPUT_INACTIVE);
        if (err != 0) {
            return err;
        }
    }

    if (!gpio_is_ready_dt(&sw_mode)) {
        return -ENODEV;
    }
    /* 起動時に 1 回読むだけなので割込は張らない。 */
    err = gpio_pin_configure_dt(&sw_mode, GPIO_INPUT);
    if (err != 0) {
        return err;
    }

    err = nrfx_gpiote_init(&gpiote, NRFX_GPIOTE_DEFAULT_CONFIG_IRQ_PRIORITY);
    if (err != 0) {
        return err;
    }

    /* CS: PPI から GPIOTE TASK 経由でハード制御。初期値 High = SPI idle */
    nrfx_gpiote_output_config_t output_config = NRFX_GPIOTE_DEFAULT_OUTPUT_CONFIG;
    output_config.drive = NRF_GPIO_PIN_H0H1;

    nrfx_gpiote_task_config_t task_config = {
        .polarity = NRF_GPIOTE_POLARITY_NONE,
        .init_val = NRF_GPIOTE_INITIAL_VALUE_HIGH,
    };

    err = nrfx_gpiote_output_configure(&gpiote, CS_PIN, &output_config, &task_config);
    if (err != 0) {
        return err;
    }

    nrfx_gpiote_out_task_enable(&gpiote, CS_PIN);
    nrfx_gpiote_out_set(&gpiote, CS_PIN);   /* idle High (PPI がトグル) */
    return 0;
}


void gpio_ui_takeover(bool on)
{
    ui_takeover = on;
}

bool gpio_sw_pressed(void)
{
    return gpio_pin_get_dt(&sw_mode) == 1;
}

void gpio_led_show_binary(uint8_t value)
{
    gpio_pin_set_dt(&led_sync, value & 0x1);
    gpio_pin_set_dt(&led_rec,  (value >> 1) & 0x1);
}


void gpio_sync_led_set(bool on)
{
    if (ui_takeover) {
        return;
    }
    gpio_pin_set_dt(&led_sync, on ? 1 : 0);
}

/* 計測中 LED: RECORDING 中は点灯しっぱなし、終了で消灯 (点滅なし = 割込なし)。
 * pawr_recv から毎 10ms 呼ばれるが、冪等 (状態が変わった時だけピンを書く) なので
 * 実際に叩くのは計測開始で 1 回点灯・終了で 1 回消灯の 2 回だけ。計測に影響しない。 */
static bool rec_led_state;

void gpio_rec_led_set(bool on)
{
    if (ui_takeover) {
        return;
    }
    if (on == rec_led_state) {
        return;
    }
    rec_led_state = on;
    gpio_pin_set_dt(&led_rec, on ? 1 : 0);
}

void gpio_cs_low(void)
{
    nrfx_gpiote_out_clear(&gpiote, CS_PIN);
}

void gpio_cs_high(void)
{
    nrfx_gpiote_out_set(&gpiote, CS_PIN);
}

uint32_t gpio_cs_clear_task_address_get(void)
{
    return nrfx_gpiote_clr_task_address_get(&gpiote, CS_PIN);
}

uint32_t gpio_cs_set_task_address_get(void)
{
    return nrfx_gpiote_set_task_address_get(&gpiote, CS_PIN);
}
