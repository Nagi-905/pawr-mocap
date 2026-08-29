#ifndef GPIO_H
#define GPIO_H

/* Sync LED (P0.12) と CS ピン制御。CS は GPIOTE task 経由で PPI とソフト両方から叩ける。 */

#include <stdint.h>
#include <stdbool.h>

int  gpio_init(void);

/* 起動時のモードセレクト用 (master と同じ API)。takeover 中は LED setter が
 * 何もしないので、mode.c が LED を占有できる。 */
bool gpio_sw_pressed(void);
void gpio_led_show_binary(uint8_t value);  /* LED0=bit0, LED1=bit1 */
void gpio_ui_takeover(bool on);

/* PAwR sync 状態を反映 (LED0 = P0.12) */
void gpio_sync_led_set(bool on);
void gpio_rec_led_set(bool on);   /* 計測中 LED (P0.16) */

/* CS 制御 (spi.c から呼ぶ) */
void gpio_cs_low(void);
void gpio_cs_high(void);

uint32_t gpio_cs_clear_task_address_get(void);
uint32_t gpio_cs_set_task_address_get(void);

#endif
