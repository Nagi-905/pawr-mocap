#ifndef CLOCK_H
#define CLOCK_H

/* HFXO を起動 (BLE / TIMER1 の 16 MHz / 1 MHz 運用の精度クロック源)。 */
void clock_init();

#endif