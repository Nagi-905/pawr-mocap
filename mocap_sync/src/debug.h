/* ロジアナ用デバッグピン (P0.30, HY0020 空きピン)。
 * パルス個数で発生源を識別する:
 *   1 pulse  … PAwR recv 入口
 *   2 pulses … Response 送信要求 (deadline critical, PAwR RX から 1.25 ms 以内)
 *   3 pulses … TIMER1 CC1 IRQ (spim_start_sample 呼出, 2 ms 周期 × 5)
 *   4 pulses … SPIM DONE IRQ  (SPI 転送完了, 2 ms 周期 × 5)
 *
 * リリース時は DBG_ENABLE を 0 にする。マクロは空展開されるので配線・コードは残せる。 */

#ifndef DEBUG_H
#define DEBUG_H

#ifndef DBG_ENABLE
#define DBG_ENABLE 1
#endif

#if DBG_ENABLE

#include <hal/nrf_gpio.h>

#define DBG_PIN 30

static inline void dbg_init(void)
{
    nrf_gpio_cfg_output(DBG_PIN);
    nrf_gpio_pin_clear(DBG_PIN);
}

/* N 個パルス。1 パルス ≈ 200 ns (Cortex-M4 @ 64 MHz, __NOP×数個)。
 * IRQ 内から呼ぶので k_busy_wait は使わない。 */
static inline void dbg_pulses(unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        nrf_gpio_pin_set(DBG_PIN);
        __asm volatile ("nop; nop; nop; nop; nop; nop; nop; nop;");
        nrf_gpio_pin_clear(DBG_PIN);
        __asm volatile ("nop; nop; nop; nop; nop; nop; nop; nop;");
    }
}

#define DBG_MARK_PAWR_RECV()   dbg_pulses(1)
#define DBG_MARK_RESP_SEND()   dbg_pulses(2)
#define DBG_MARK_TIMER_CC1()   dbg_pulses(3)
#define DBG_MARK_SPIM_DONE()   dbg_pulses(4)

#else  /* DBG_ENABLE == 0 */

static inline void dbg_init(void)      {}
#define DBG_MARK_PAWR_RECV()   ((void)0)
#define DBG_MARK_RESP_SEND()   ((void)0)
#define DBG_MARK_TIMER_CC1()   ((void)0)
#define DBG_MARK_SPIM_DONE()   ((void)0)

#endif  /* DBG_ENABLE */

#endif  /* DEBUG_H */
