/* ロジアナ用デバッグピン (P0.30, HY0020 空きピン)。
 * パルス個数で発生源を識別する:
 *   1 pulse  … pawr_data_request_cb 入口 (10 ms 周期 subevent 送信要求)
 *   2 pulses … pawr_response_cb 入口 (slot 毎の Response 受信, 最大 NUM_NODES × /10ms)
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

static inline void dbg_pulses(unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        nrf_gpio_pin_set(DBG_PIN);
        __asm volatile ("nop; nop; nop; nop; nop; nop; nop; nop;");
        nrf_gpio_pin_clear(DBG_PIN);
        __asm volatile ("nop; nop; nop; nop; nop; nop; nop; nop;");
    }
}

#define DBG_MARK_DATA_REQ()    dbg_pulses(1)
#define DBG_MARK_RESP_RECV()   dbg_pulses(2)

#else  /* DBG_ENABLE == 0 */

static inline void dbg_init(void)      {}
#define DBG_MARK_DATA_REQ()    ((void)0)
#define DBG_MARK_RESP_RECV()   ((void)0)

#endif  /* DBG_ENABLE */

#endif  /* DEBUG_H */
