#ifndef SPI_H
#define SPI_H

#include <stddef.h>
#include <stdint.h>

/* センサ初期化用ブロッキング SPI。CS は gpio.c 経由で手動制御する。 */

#include <stdint.h>
#include <stddef.h>

int spi_init();
void spi_uninit();
int spi_write(uint8_t addr, const uint8_t *data, size_t len);
int spi_read(uint8_t addr, uint8_t *recv, size_t len);

#endif 