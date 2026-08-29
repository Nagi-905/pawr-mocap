/* デバッグモードの mode 選択 UI。
 * LED に mode を 2 進表示し、短押しで巡回、長押しで確定する。 */

#include "mode.h"
#include "buzzer.h"
#include "gpio.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#define POLL_MS          10
#define STABLE_MS        40
#define LONG_PRESS_MS    1500
#define MODE_COUNT       4

static bool    sw_state;
static bool    sw_raw;
static int64_t sw_raw_since;

static void sw_update(void)
{
    bool raw = gpio_sw_pressed();

    if (raw != sw_raw) {
        sw_raw = raw;
        sw_raw_since = k_uptime_get();
    } else if (raw != sw_state &&
               k_uptime_get() - sw_raw_since >= STABLE_MS) {
        sw_state = raw;
    }
}

static void wait_release(void)
{
    while (sw_state) {
        k_msleep(POLL_MS);
        sw_update();
    }
}

int mode_select(void)
{
    int     mode     = 0;
    int64_t press_ms = 0;

    gpio_ui_takeover(true);
    printk("Debug mode: select\n");
    buzzer_beep_short();

    sw_state     = true;
    sw_raw       = true;
    sw_raw_since = k_uptime_get();
    wait_release();

    while (1) {
        k_msleep(POLL_MS);
        sw_update();
        gpio_led_show_binary((uint8_t)mode);

        if (sw_state) {
            if (press_ms == 0) {
                press_ms = k_uptime_get();
            } else if (k_uptime_get() - press_ms >= LONG_PRESS_MS) {
                break;
            }
            continue;
        }

        if (press_ms != 0) {
            press_ms = 0;
            mode     = (mode + 1) % MODE_COUNT;
            buzzer_beep_short();
        }
    }

    buzzer_beep_long();

    /* 長押しのまま抜けるので、離して安定するまで通常動作に戻さない。 */
    wait_release();
    k_msleep(STABLE_MS);
    gpio_ui_takeover(false);

    return mode;
}
