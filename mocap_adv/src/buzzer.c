/* PWM ブザー実装。
 *
 * Zephyr PWM API で period を指定 → duty 50% で発振 (アクティブ)。
 * period=0 で無音。
 *
 * パターン再生は system work queue 上で 1 音ずつ順に鳴らす。
 * 呼出側 (state.c / battery.c / ble.c) はブロックされない。 */

#include "buzzer.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/devicetree.h>

static const struct pwm_dt_spec buzzer =
    PWM_DT_SPEC_GET(DT_ALIAS(pwm_buzzer0));

/* ---------------------------------------------------------
 * 1 音の記述: 周波数 [Hz] と 持続 [ms]
 * hz == 0 は無音間隙。
 * --------------------------------------------------------- */
typedef struct {
    uint16_t hz;
    uint16_t ms;
} tone_t;

/* パターン最大 8 音 (起承転結+間) */
#define TONE_MAX  8
static tone_t seq[TONE_MAX];
static uint8_t seq_len;
static uint8_t seq_idx;

static struct k_work_delayable seq_work;

static void tone_set(uint16_t hz)
{
    if (hz == 0) {
        /* 無音: pulse=0 */
        pwm_set_dt(&buzzer, 1000000U, 0);
        return;
    }
    uint32_t period_ns = 1000000000UL / hz;
    pwm_set_dt(&buzzer, period_ns, period_ns / 2);   /* duty 50% */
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


/* ---------------------------------------------------------
 * パターン定義
 * --------------------------------------------------------- */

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

void buzzer_beep_ready(void)
{
    /* 2 音上昇 (準備 OK, 触覚的に「ピポ」) */
    static const tone_t t[] = {
        {2000, 100}, {0, 50}, {4000, 150}
    };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_rec_start(void)
{
    /* 高音 1 発 (Recording ON) */
    static const tone_t t[] = { {4000, 150} };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_rec_stop(void)
{
    /* 低音 2 発 (Recording OFF) */
    static const tone_t t[] = {
        {1500, 100}, {0, 50}, {1500, 100}
    };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_saved(void)
{
    /* 3 音上昇 + 最後を長く「ピピピーッ」= SD への f_sync/close 完了。
     * これが鳴ったら microSD を抜いてよい (rec_stop より音数が多く区別可)。 */
    static const tone_t t[] = {
        {2000, 120}, {0, 40}, {3000, 120}, {0, 40}, {4000, 250}
    };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_rec_abort(void)
{
    /* SD 不調で計測を自動終了したときのアラーム (高低交互, error とも区別)。 */
    static const tone_t t[] = {
        {2500, 150}, {0, 60}, {1000, 150}, {0, 60},
        {2500, 150}, {0, 60}, {1000, 250}
    };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_low_batt(void)
{
    /* 短い低音 pip (60 秒毎に呼ばれる想定) */
    static const tone_t t[] = { {1000, 50} };
    play(t, ARRAY_SIZE(t));
}

void buzzer_beep_error(void)
{
    /* 低音 4 連発 (エラー) */
    static const tone_t t[] = {
        {500, 100}, {0, 50},
        {500, 100}, {0, 50},
        {500, 100}, {0, 50},
        {500, 100},
    };
    play(t, ARRAY_SIZE(t));
}


/* ---------------------------------------------------------
 * Init
 * --------------------------------------------------------- */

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
