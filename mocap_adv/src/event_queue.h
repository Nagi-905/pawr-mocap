#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

/* Event Assembler + RAM リングバッファ。
 *
 * pawr_response_cb (10ms 毎、slot 単位) から event_queue_add_node() を呼ぶと、
 * 内部で event_counter を追跡し、同 event 内は同一 master_event_t に集約する。
 * event_counter が変化した時点で「1つ前の event」を finalize してキューに投入。
 *
 * SD Writer スレッドは event_queue_pop() で 1 event ずつ取り出して 8kB Buffer
 * に詰める。 */

#include <stdbool.h>
#include <stdint.h>

#include "common.h"

int  event_queue_init(void);

/* セッション開始時にリングと組立中 event をクリア (前計測の残留を捨てる)。 */
void event_queue_reset(void);

/* PAwR ISR コンテキストから呼ぶ。slot に該当する node_data_t を埋める。
 *   pkt == NULL: 未応答 (bitmap ビット立てない) */
void event_queue_add_node(uint16_t event_counter,
                          uint8_t  slot,
                          const slave_packet_t *pkt);

/* SD Writer が呼ぶ (block しない、空なら false)。 */
bool event_queue_pop(master_event_t *out);

/* Recording 停止時に組立中の event を強制 finalize してキューへ push。
 * 次 event_counter を待たずに現行 event を確定させる。 */
void event_queue_flush_current(void);

/* デバッグ用: 現在 queue に溜まっている event 数 */
uint8_t event_queue_pending(void);

/* デバッグ用: 溢れて捨てた event 数 (SD 書込が追いつかない場合) */
uint32_t event_queue_drop_count(void);

#endif
