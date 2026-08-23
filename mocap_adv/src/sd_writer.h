#ifndef SD_WRITER_H
#define SD_WRITER_H

/* SD Write Buffer (8kB × 2, ダブルバッファ) + Writer / Sync スレッド。
 *
 * 起動時 sd_writer_init() で 2 スレッドが待機状態で起動する。
 * sd_writer_start_session() で新しいファイルを open し、event_queue から
 * dequeue → 8kB Buffer 埋め → f_write の流れが動き出す。
 * sd_writer_stop_session() で残バッファを flush + close。 */

#include <stdbool.h>

/* sd_writer_stop_session() 戻り値:
 *   SD_STOP_SAVED (0)     : f_sync + close 完了 = microSD へ確実に保存 (抜去可)
 *   SD_STOP_NO_SESSION(>0): SD 無し (log-only モード) で保存対象なし
 *   負値                  : close 失敗 or セッション中の書込エラー (保存不完全) */
#define SD_STOP_SAVED       0
#define SD_STOP_NO_SESSION  1

int  sd_writer_init(void);

/* 起動時の SD mount (fs_mount を writer スレッドの大スタックで実行)。 */
int  sd_writer_mount(void);

int  sd_writer_start_session(void);
int  sd_writer_stop_session(void);

/* SD セッションが実際にアクティブ (SD 有り + open 済み) か。
 * SD 無しの log-only モードでは false。event_queue へ積むかの判定に使う。 */
bool sd_writer_is_active(void);

/* 連続書込失敗が続き SD 不調とみなせる状態か (計測を自動終了する判定用)。 */
bool sd_writer_should_abort(void);

#endif
