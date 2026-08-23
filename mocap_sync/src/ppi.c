/* TIMER / GPIOTE / SPIM 間のイベント配線 (nRF52832 単一 GPPI ドメイン)。
 * 各モジュールの event/task アドレスを繋いで CPU を介さず動くようにする。 */

#include "ppi.h"
#include "timer.h"
#include "spim.h"
#include "gpio.h"

#include <helpers/nrfx_gppi.h>
#include <nrfx.h>

#include <zephyr/sys/printk.h>


/*
 * nRF52832 PPI
 *
 * PPI #0 : TIMER1 CC0 -> CS LOW
 * PPI #1 : SPIM END   -> CS HIGH
 * PPI #2 : SPIM END   -> TIMER2 COUNT
 * PPI #3 : TIMER2 CC0 -> TIMER1 STOP
 */
#define PPI_CH_CS_LOW       0
#define PPI_CH_CS_HIGH      1
#define PPI_CH_TIMER2_COUNT 2
#define PPI_CH_TIMER1_STOP  3


int ppi_init(void)
{
    int err;


    /*
     * ==================================================
     * PPI #0
     *
     * TIMER1 CC0 -> CS LOW
     * ==================================================
     */

    err = nrfx_gppi_ep_to_ch_attach(
            timer1_compare0_event_address_get(),
            PPI_CH_CS_LOW);

    if (err != 0)
    {
        printk("PPI CS_LOW event failed: %d\n", err);
        return err;
    }


    err = nrfx_gppi_ep_to_ch_attach(
            gpio_cs_clear_task_address_get(),
            PPI_CH_CS_LOW);

    if (err != 0)
    {
        printk("PPI CS_LOW task failed: %d\n", err);
        return err;
    }


    /*
     * ==================================================
     * PPI #1
     *
     * SPIM END -> CS HIGH
     * ==================================================
     */

    err = nrfx_gppi_ep_to_ch_attach(
            spim_end_event_address_get(),
            PPI_CH_CS_HIGH);

    if (err != 0)
    {
        printk("PPI CS_HIGH event failed: %d\n", err);
        return err;
    }


    err = nrfx_gppi_ep_to_ch_attach(
            gpio_cs_set_task_address_get(),
            PPI_CH_CS_HIGH);

    if (err != 0)
    {
        printk("PPI CS_HIGH task failed: %d\n", err);
        return err;
    }


    /*
     * ==================================================
     * PPI #2
     *
     * SPIM END -> TIMER2 COUNT
     * ==================================================
     */

    err = nrfx_gppi_ep_to_ch_attach(
            spim_end_event_address_get(),
            PPI_CH_TIMER2_COUNT);

    if (err != 0)
    {
        printk("PPI TIMER2 COUNT event failed: %d\n", err);
        return err;
    }


    err = nrfx_gppi_ep_to_ch_attach(
            timer2_count_task_address_get(),
            PPI_CH_TIMER2_COUNT);

    if (err != 0)
    {
        printk("PPI TIMER2 COUNT task failed: %d\n", err);
        return err;
    }


    /*
     * ==================================================
     * PPI #3
     *
     * TIMER2 CC0 -> TIMER1 STOP
     * ==================================================
     */

    err = nrfx_gppi_ep_to_ch_attach(
            timer2_compare0_event_address_get(),
            PPI_CH_TIMER1_STOP);

    if (err != 0)
    {
        printk("PPI TIMER1 STOP event failed: %d\n", err);
        return err;
    }


    err = nrfx_gppi_ep_to_ch_attach(
            timer1_stop_task_address_get(),
            PPI_CH_TIMER1_STOP);

    if (err != 0)
    {
        printk("PPI TIMER1 STOP task failed: %d\n", err);
        return err;
    }


    /*
     * ==================================================
     * PPI enable
     * ==================================================
     *
     * nRF52832 = single-domain PPI
     *
     * domain_id = 0
     */

    /* CS_LOW/CS_HIGH は CPU 駆動に変更したため PPI からは外す
     * (spim.c: spim_start_sample で Low, spim_handler で High)。 */
    nrfx_gppi_channels_enable(
        0,
        NRFX_BIT(PPI_CH_TIMER2_COUNT) |
        NRFX_BIT(PPI_CH_TIMER1_STOP));

    printk("PPI initialized\n");

    return 0;
}