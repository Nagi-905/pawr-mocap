#ifndef SD_H
#define SD_H

/* microSD 制御 (FatFs 経由)。
 * "sdcard_" プレフィックスは Zephyr subsys/sd の関数名との衝突回避のため。
 *
 * 起動時:  sdcard_init()      → SD カード検出 + mount
 * 録画開始: sdcard_open_next() → event_%04u.bin を新規作成 (連番)
 * 書込:    sdcard_write()     → 8kB 単位で呼ばれる想定
 * 同期:    sdcard_sync()      → 1 秒毎に呼ばれる想定
 * 録画終了: sdcard_close()    → close + sync */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

int  sdcard_init(void);
bool sdcard_is_mounted(void);

/* 次の連番でファイルを新規 open。成功時 0、失敗時 <0。 */
int  sdcard_open_next(void);

int  sdcard_write(const uint8_t *data, size_t len);
int  sdcard_sync(void);
int  sdcard_close(void);

/* 現在 open 中のファイルのバイト書込済カウント (デバッグ用) */
uint32_t sdcard_bytes_written(void);

#endif
