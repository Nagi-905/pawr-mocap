/* Event Assembler + リングバッファ。
 *
 * 設計:
 *   - リング容量 10 event (=100ms 分の一時保持)
 *   - "current event" は cur_ev に個別に保持し、pawr_response_cb で埋める
 *   - event_counter が変化 → 前 event を finalize → ring に push → cur を初期化
 *   - リングが満杯なら drop_count++ (SD 書込追いつかない状況)
 *
 * ISR コンテキストからも呼ばれるため、リング操作はスピンロック保護。 */

#include "event_queue.h"
#include "common.h"

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>
#include <zephyr/sys/printk.h>

#include <string.h>

#define QUEUE_DEPTH  10

static master_event_t ring[QUEUE_DEPTH];
static uint8_t  ring_head;   /* pop 位置 */
static uint8_t  ring_tail;   /* push 位置 */
static uint8_t  ring_count;
static uint32_t drop_count;

static struct k_spinlock lock;

/* Assembler 一時 (現在組立中の 1 event) */
static master_event_t cur_ev;
static uint16_t       cur_ec;
static bool           cur_valid;

/* 計測開始基準 (0 始まり化)。ファイル内の event_counter / master_ts_us を
 * 計測開始からの相対値にする (解析しやすさのため)。base_pending は
 * event_queue_reset() で立ち、最初の event で確定する。 */
static bool           base_pending;
static uint16_t       base_ec;
static uint64_t       base_ts_us;


static void init_current(uint16_t ec)
{
    /* kernel tick (32768Hz) 由来で ~30.5µs 分解能。k_uptime_get() の 1ms より細かい。 */
    uint64_t now_us = k_ticks_to_us_near64(k_uptime_ticks());

    /* 計測開始の最初の event で基準を確定 → 以降は相対値 (0 始まり) */
    if (base_pending) {
        base_ec     = ec;
        base_ts_us  = now_us;
        base_pending = false;
    }

    /* event_counter は計測開始 event を 0 とする相対値 (16bit, 欠損は飛びで残る)。
     * master_ts_us は計測開始からの経過 µs (先頭 event = 0)。 */
    cur_ev.event_counter   = (uint16_t)(ec - base_ec);
    cur_ev.master_ts_us    = now_us - base_ts_us;
    cur_ev.received_bitmap = 0;

    /* 全 slot を「未応答」でプリセット */
    for (uint8_t i = 0; i < NODE_SLOT_MAX; i++) {
        node_data_t *n = &cur_ev.nodes[i];
        n->node_id = i;
        n->flags   = NODE_FLAG_UNRESPONSIVE;
        for (uint8_t s = 0; s < SAMPLE_COUNT_PER_EVENT; s++) {
            n->samples[s].ax = IMU_SAMPLE_INVALID_FILL;
            n->samples[s].ay = IMU_SAMPLE_INVALID_FILL;
            n->samples[s].az = IMU_SAMPLE_INVALID_FILL;
            n->samples[s].gx = IMU_SAMPLE_INVALID_FILL;
            n->samples[s].gy = IMU_SAMPLE_INVALID_FILL;
            n->samples[s].gz = IMU_SAMPLE_INVALID_FILL;
        }
        n->reserved[0] = 0;
        n->reserved[1] = 0;
    }

    cur_ec    = ec;
    cur_valid = true;
}

static void push_current_to_ring(void)
{
    if (!cur_valid) return;

    if (ring_count >= QUEUE_DEPTH) {
        drop_count++;
        cur_valid = false;
        return;
    }

    memcpy(&ring[ring_tail], &cur_ev, sizeof(cur_ev));
    ring_tail = (ring_tail + 1) % QUEUE_DEPTH;
    ring_count++;
    cur_valid = false;
}


int event_queue_init(void)
{
    ring_head  = 0;
    ring_tail  = 0;
    ring_count = 0;
    drop_count = 0;
    cur_valid  = false;
    base_pending = true;
    return 0;
}

/* セッション開始時に呼ぶ。前セッションの stop で flush されたが assembler が
 * drain し切れずリングに残ったイベントを破棄する (残すと次ファイル先頭に
 * 前計測の 1 イベントが紛れ込み、偽の ec ギャップになる)。drop_count は保持しない。 */
void event_queue_reset(void)
{
    k_spinlock_key_t key = k_spin_lock(&lock);
    ring_head  = 0;
    ring_tail  = 0;
    ring_count = 0;
    cur_valid  = false;
    base_pending = true;   /* 次の最初の event で ec/ts の基準を取り直す (0 始まり) */
    k_spin_unlock(&lock, key);
}


void event_queue_add_node(uint16_t event_counter,
                          uint8_t  slot,
                          const slave_packet_t *pkt)
{
    if (slot >= NODE_SLOT_MAX) return;

    k_spinlock_key_t key = k_spin_lock(&lock);

    /* 別 event に切り替わった: 現行を finalize */
    if (cur_valid && event_counter != cur_ec) {
        push_current_to_ring();
    }
    if (!cur_valid) {
        init_current(event_counter);
    }

    if (pkt != NULL) {
        /* 受信あり */
        node_data_t *n = &cur_ev.nodes[slot];
        n->node_id = slot;
        n->flags   = pkt->flags;   /* Slave の flags (bits 0-5) をそのまま保存 */
        memcpy(n->samples, pkt->samples,
               sizeof(imu_sample_t) * SAMPLE_COUNT_PER_EVENT);
        /* reserved は 0 のまま */
        cur_ev.received_bitmap |= (uint16_t)(1U << slot);
    }
    /* pkt == NULL: init_current で埋めた未応答値そのまま */

    k_spin_unlock(&lock, key);
}


bool event_queue_pop(master_event_t *out)
{
    if (out == NULL) return false;

    bool ok = false;
    k_spinlock_key_t key = k_spin_lock(&lock);
    if (ring_count > 0) {
        memcpy(out, &ring[ring_head], sizeof(*out));
        ring_head = (ring_head + 1) % QUEUE_DEPTH;
        ring_count--;
        ok = true;
    }
    k_spin_unlock(&lock, key);
    return ok;
}


void event_queue_flush_current(void)
{
    k_spinlock_key_t key = k_spin_lock(&lock);
    push_current_to_ring();
    k_spin_unlock(&lock, key);
}


uint8_t event_queue_pending(void)
{
    k_spinlock_key_t key = k_spin_lock(&lock);
    uint8_t c = ring_count;
    k_spin_unlock(&lock, key);
    return c;
}

uint32_t event_queue_drop_count(void)
{
    return drop_count;
}
