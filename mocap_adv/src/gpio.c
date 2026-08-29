/* SW 入力 + 2 LED 出力の GPIO 管理。
 * SW は割り込み駆動、debounce 50 ms、state.c にトグル通知。
 * LED は 50 ms 周期スレッドで state に応じたパターンを描く。
 *
 * LED 構成 (HY0020 使用可能ピンに合わせて 3 → 2 個へ削減):
 *   LED0 (BLE OK) : 起動後常時点灯
 *   LED1 (state)  : Ready=点灯 / Recording=1Hz 点滅 (兼用) */

#include "gpio.h"
#include "state.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/devicetree.h>

/* ---------------------------------------------------------
 * DT specs
 * --------------------------------------------------------- */

static const struct gpio_dt_spec led_bleok =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led_state =
    GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec sw_record =
    GPIO_DT_SPEC_GET(DT_ALIAS(sw0),  gpios);


/* ---------------------------------------------------------
 * SW 割り込み + debounce (両エッジ + 安定待ち + 専用スレッド)
 *
 * EDGE_BOTH の各エッジで sem を立て、専用スレッドが「SW_STABLE_MS の間
 * エッジが来なくなる = 安定」まで待ってからピン状態を確定する。
 * 押下→安定(active)で 1 回だけトグル、離す→安定(inactive)は状態更新のみ。
 * state 遷移 (sd_writer_stop_session のブロッキング含む) は専用スレッドで
 * 実行するので system work queue や ISR を塞がない。 */
#define SW_STABLE_MS  40

static struct gpio_callback sw_cb_data;
static K_SEM_DEFINE(sw_edge_sem, 0, 1);

/* mode_select() 中は SW/LED を mode.c に明け渡す。 */
static volatile bool ui_takeover;

void gpio_ui_takeover(bool on)
{
    ui_takeover = on;
    if (!on) {
        k_sem_reset(&sw_edge_sem);   /* UI 中に溜まったエッジで誤トグルしない */
    }
}

bool gpio_sw_pressed(void)
{
    return gpio_pin_get_dt(&sw_record) == 1;
}

static void sw_isr(const struct device *dev,
                   struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev); ARG_UNUSED(cb); ARG_UNUSED(pins);
    k_sem_give(&sw_edge_sem);
}

static void sw_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    bool pressed = false;

    while (1) {
        k_sem_take(&sw_edge_sem, K_FOREVER);          /* 最初のエッジを待つ */
        if (ui_takeover) {
            continue;
        }
        while (k_sem_take(&sw_edge_sem, K_MSEC(SW_STABLE_MS)) == 0) {
            /* まだバウンス中: 安定するまで待ち続ける */
        }
        if (ui_takeover) {
            continue;   /* debounce 中に UI が始まった */
        }
        bool active = (gpio_pin_get_dt(&sw_record) == 1);
        if (active && !pressed) {
            pressed = true;
            state_notify_sw_press();   /* 押下確定 → 1 回だけトグル */
        } else if (!active) {
            pressed = false;           /* 離し確定 → 状態更新のみ */
        }
    }
}
K_THREAD_DEFINE(sw_tid, 1024, sw_thread, NULL, NULL, NULL, 6, 0, 0);


/* ---------------------------------------------------------
 * LED 表示スレッド
 * --------------------------------------------------------- */

static uint32_t blink_tick;

/* SD 不調で計測を自動終了したときのアラーム表示。SW 押下で解除。 */
static volatile bool sd_alert;
void gpio_sd_alert(bool on) { sd_alert = on; }

static void set_leds(int bleok, int state)
{
    gpio_pin_set_dt(&led_bleok, bleok);
    gpio_pin_set_dt(&led_state, state);
}

void gpio_led_show_binary(uint8_t value)
{
    set_leds(value & 0x1, (value >> 1) & 0x1);
}

static void led_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    while (1) {
        k_sleep(K_MSEC(50));
        if (ui_takeover) {
            continue;
        }
        blink_tick++;

        /* SD アラート中は state に関わらず両 LED を高速点滅 (5Hz) */
        if (sd_alert) {
            int on = ((blink_tick / 2) % 2) == 0;
            set_leds(on, on);
            continue;
        }

        app_state_t st = state_current();

        switch (st) {
        case STATE_RECORDING: {
            /* LED0 は BLE OK として点灯維持、LED1 が 1Hz 点滅 */
            int on = ((blink_tick / 10) % 2) == 0;
            set_leds(1, on);
            break;
        }
        case STATE_READY:
            set_leds(1, 1);
            break;
        case STATE_BLE_OK:
            set_leds(1, 0);
            break;
        default:  /* STATE_INIT */
            set_leds(0, 0);
            break;
        }
    }
}

K_THREAD_DEFINE(led_tid, 1024, led_thread, NULL, NULL, NULL,
                10, 0, 0);


/* ---------------------------------------------------------
 * Low-battery hint (buzzer 側が参照する)
 * --------------------------------------------------------- */
static volatile bool low_batt;
void gpio_low_battery_warn(bool warn) { low_batt = warn; }


/* ---------------------------------------------------------
 * Init
 * --------------------------------------------------------- */

int gpio_init(void)
{
    int err;

    const struct gpio_dt_spec *leds[] = { &led_bleok, &led_state };
    for (size_t i = 0; i < ARRAY_SIZE(leds); i++) {
        if (!gpio_is_ready_dt(leds[i])) {
            return -ENODEV;
        }
        err = gpio_pin_configure_dt(leds[i], GPIO_OUTPUT_INACTIVE);
        if (err != 0) return err;
    }

    if (!gpio_is_ready_dt(&sw_record)) {
        return -ENODEV;
    }
    err = gpio_pin_configure_dt(&sw_record, GPIO_INPUT);
    if (err != 0) return err;

    err = gpio_pin_interrupt_configure_dt(&sw_record, GPIO_INT_EDGE_BOTH);
    if (err != 0) return err;

    gpio_init_callback(&sw_cb_data, sw_isr, BIT(sw_record.pin));
    err = gpio_add_callback(sw_record.port, &sw_cb_data);
    if (err != 0) return err;

    printk("GPIO initialized (SW=P0.%02u, LED0=P0.12, LED1=P0.16)\n",
           sw_record.pin);
    return 0;
}
