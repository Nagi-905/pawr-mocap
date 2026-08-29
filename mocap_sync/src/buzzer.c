/* PWM ブザー実装 (mocap_adv の buzzer.c を最小構成にしたもの)。
 *
 * period を指定 → duty 50% で発振。パターン再生は system work queue 上で
 * 1 音ずつ順に鳴らす (呼出側はブロックしない)。 */

#include "buzzer.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/devicetree.h>

#include <string.h>

static const struct pwm_dt_spec buzzer =
    PWM_DT_SPEC_GET(DT_ALIAS(pwm_buzzer0));

typedef struct {
    uint16_t hz;   /* 0 なら無音 */
    uint16_t ms;
} tone_t;

#define TONE_MAX  4
static tone_t seq[TONE_MAX];
static uint8_t seq_len;
static uint8_t seq_idx;

static struct k_work_delayable seq_work;

static void tone_set(uint16_t hz)
{
    if (hz == 0) {
        pwm_set_dt(&buzzer, 1000000U, 0);
        return;
    }
    uint32_t period_ns = 1000000000UL / hz;
    pwm_set_dt(&buzzer, period_ns, period_ns / 2);
}

static void seq_step(struct k_work *w)
{
    ARG_UNUSED(w);
    if (seq_idx >= seq_len) {
        tone_set(0);
        return;
    }
    tone_t *t = &seq[seq_idx++];
    tone_set(t->hz);
    (void)k_work_reschedule(&seq_work, K_MSEC(t->ms));
}

static void play(const tone_t *tones, uint8_t n)
{
    if (n > TONE_MAX) n = TONE_MAX;
    (void)k_work_cancel_delayable(&seq_work);
    memcpy(seq, tones, n * sizeof(tone_t));
    seq_len = n;
    seq_idx = 0;
    (void)k_work_schedule(&seq_work, K_NO_WAIT);
}


void buzzer_beep_boot(void)
{
    static const tone_t t[] = { {2000, 100} };
    play(t, ARRAY_SIZE(t));
}

/* デバッグ用。本番音 (500 の倍数) と重ならない低音にする。 */
void buzzer_beep_short(void)
{
    static const tone_t t[] = { {700, 50} };
    play(t, ARRAY_SIZE(t));
}

/* 確定は下降形。本番の合図はすべて上昇形。 */
void buzzer_beep_long(void)
{
    static const tone_t t[] = { {900, 80}, {0, 20}, {700, 100} };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_sync(void)
{
    /* 2 音上昇 (Master と sync 確立) */
    static const tone_t t[] = { {2000, 100}, {0, 50}, {4000, 150} };
    play(t, ARRAY_SIZE(t));
}


int buzzer_init(void)
{
    if (!pwm_is_ready_dt(&buzzer)) {
        printk("Buzzer PWM not ready\n");
        return -ENODEV;
    }
    k_work_init_delayable(&seq_work, seq_step);
    tone_set(0);
    printk("Buzzer initialized (PWM0, P0.18)\n");
    return 0;
}
