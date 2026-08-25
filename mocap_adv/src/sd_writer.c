/* SD Write Buffer: 2 バッファの role swap (fill_idx に詰める / write_idx を
 * f_write) + Writer スレッド。event_queue_pop → fill 満杯で swap → writer が
 * write_idx を書き出す。 */

#include "sd_writer.h"
#include "common.h"
#include "event_queue.h"
#include "sd.h"
#include "buzzer.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <errno.h>
#include <string.h>

/* RAM 予算の都合で 4kB × 2。約6event/バッファ (396B×6, 60ms分)。 */
#define SD_BUF_SIZE   4096U

static uint8_t buf_a[SD_BUF_SIZE];
static uint8_t buf_b[SD_BUF_SIZE];
static uint8_t *bufs[2] = { buf_a, buf_b };

static uint8_t  fill_idx;    /* Assembler が埋めるバッファ */
static uint8_t  write_idx;   /* Writer が書き出すバッファ */
static uint16_t fill_offset; /* fill バッファの書込位置 */
static uint16_t write_len;   /* write バッファの有効バイト数 */

static K_SEM_DEFINE(sem_write_ready, 0, 1);
static K_SEM_DEFINE(sem_write_done,  1, 1);   /* 初期は書込可能状態 */

static volatile bool session_active;

static struct k_spinlock swap_lock;


/* ---------------------------------------------------------
 * Buffer swap (fill 満杯 or session 終了時に呼ぶ)
 * --------------------------------------------------------- */
static bool swap_buffers(k_timeout_t timeout)
{
    /* 前回書込完了を待つ。timeout 付きなら詰まっていても sw_thread を固めない。 */
    if (k_sem_take(&sem_write_done, timeout) != 0) {
        return false;
    }

    k_spinlock_key_t key = k_spin_lock(&swap_lock);
    write_idx   = fill_idx;
    write_len   = fill_offset;
    fill_idx    = fill_idx ^ 1;
    fill_offset = 0;
    k_spin_unlock(&swap_lock, key);

    k_sem_give(&sem_write_ready);
    return true;
}


/* ---------------------------------------------------------
 * Assembler thread
 *   event_queue_pop → fill バッファに event を積む → 満杯で swap
 * --------------------------------------------------------- */
static void assembler_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    while (1) {
        if (!session_active) {
            k_sleep(K_MSEC(100));
            continue;
        }

        master_event_t ev;
        if (!event_queue_pop(&ev)) {
            k_sleep(K_MSEC(5));   /* Queue 空、少し待つ */
            continue;
        }

        if (fill_offset + EVENT_SIZE > SD_BUF_SIZE) {
            (void)swap_buffers(K_FOREVER);   /* 満杯: writer 完了を待って swap */
        }
        memcpy(&bufs[fill_idx][fill_offset], &ev, EVENT_SIZE);
        fill_offset += EVENT_SIZE;
    }
}
K_THREAD_DEFINE(assembler_tid, 1536, assembler_thread, NULL, NULL, NULL,
                6, 0, 0);


/* ---------------------------------------------------------
 * Writer thread
 * --------------------------------------------------------- */
static bool     write_err_logged;    /* 書込失敗の printk は 1 回だけ */
static uint32_t write_fail_chunks;   /* 書込失敗で破棄したチャンク数 (統計) */
static uint32_t consecutive_fails;   /* 連続書込失敗数 (自動終了判定用) */

/* 連続でこの数の書込チャンクが失敗したら SD 不調とみなし計測を自動終了する。 */
#define SD_ABORT_FAIL_THRESHOLD  8U

/* FatFs 操作は writer_thread (大スタック) に集約する。 */
enum sd_op { SD_OP_MOUNT, SD_OP_OPEN, SD_OP_CLOSE };
static enum sd_op      req_op;
static int             req_result;
static volatile bool   sd_op_busy;   /* writer が FatFs 操作を実行中 */
static K_SEM_DEFINE(sem_req,      0, 1);
static K_SEM_DEFINE(sem_req_done, 0, 1);

/* タイムアウトで打ち切って素早くアラーム通知する (writer 自体は完了まで処理継続)。 */
#define SD_OP_TIMEOUT  K_SECONDS(5)

static int sd_run_in_writer(enum sd_op op)
{
    if (sd_op_busy) {
        return -EBUSY;   /* 前の操作が未完了 */
    }
    k_sem_reset(&sem_req_done);
    req_op = op;
    k_sem_give(&sem_req);
    if (k_sem_take(&sem_req_done, SD_OP_TIMEOUT) != 0) {
        return -ETIMEDOUT;   /* 期限内に完了せず。writer はまだ処理中 */
    }
    return req_result;
}

static void do_write_chunk(void)
{
    int n = sdcard_write(bufs[write_idx], write_len);
    if (n < 0) {
        /* 失敗毎の printk はログ洪水になるので 1 回だけ記録する。 */
        write_fail_chunks++;
        consecutive_fails++;
        if (!write_err_logged) {
            printk("SD Writer: write fail %d (further errors suppressed)\n", n);
            write_err_logged = true;
        }
    } else {
        consecutive_fails = 0;
    }
}

static void writer_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    struct k_poll_event ev[2] = {
        K_POLL_EVENT_STATIC_INITIALIZER(K_POLL_TYPE_SEM_AVAILABLE,
            K_POLL_MODE_NOTIFY_ONLY, &sem_write_ready, 0),
        K_POLL_EVENT_STATIC_INITIALIZER(K_POLL_TYPE_SEM_AVAILABLE,
            K_POLL_MODE_NOTIFY_ONLY, &sem_req, 0),
    };

    while (1) {
        k_poll(ev, 2, K_FOREVER);

        /* mount/open/close コマンド */
        if (ev[1].state == K_POLL_STATE_SEM_AVAILABLE) {
            k_sem_take(&sem_req, K_NO_WAIT);
            sd_op_busy = true;
            switch (req_op) {
            case SD_OP_MOUNT: req_result = sdcard_init();      break;
            case SD_OP_OPEN:  req_result = sdcard_open_next(); break;
            case SD_OP_CLOSE: req_result = sdcard_close();     break;
            }
            sd_op_busy = false;
            k_sem_give(&sem_req_done);
        }

        /* データチャンク書込 */
        if (ev[0].state == K_POLL_STATE_SEM_AVAILABLE) {
            k_sem_take(&sem_write_ready, K_NO_WAIT);
            do_write_chunk();
            k_sem_give(&sem_write_done);
        }

        ev[0].state = K_POLL_STATE_NOT_READY;
        ev[1].state = K_POLL_STATE_NOT_READY;
    }
}

/* 連続書込失敗が閾値を超えた = SD 不調。main が計測を自動終了する。 */
bool sd_writer_should_abort(void)
{
    return session_active && (consecutive_fails >= SD_ABORT_FAIL_THRESHOLD);
}
K_THREAD_DEFINE(writer_tid, 3072, writer_thread, NULL, NULL, NULL,
                8, 0, 0);

/* fs_sync は計測終了時 (sd_writer_stop_session) に1回だけ行う。 */

int sd_writer_init(void)
{
    fill_idx    = 0;
    write_idx   = 1;
    fill_offset = 0;
    write_len   = 0;
    session_active = false;
    printk("sd_writer: ready (2 x %u B buffers)\n", SD_BUF_SIZE);
    return 0;
}

bool sd_writer_is_active(void)
{
    return session_active;
}

/* 起動時の SD mount。fs_mount を writer スレッド (大スタック) で実行する。 */
int sd_writer_mount(void)
{
    return sd_run_in_writer(SD_OP_MOUNT);
}

int sd_writer_start_session(void)
{
    /* mount/open とも writer スレッドで実行する (fs_* を小スタックで走らせない)。 */
    int err = sd_run_in_writer(SD_OP_MOUNT);
    if (err != 0) {
        printk("sd_writer: mount failed %d (no SD -> log-only)\n", err);
        return err;
    }

    err = sd_run_in_writer(SD_OP_OPEN);
    if (err != 0) {
        printk("sd_writer: open failed %d (no SD -> log-only)\n", err);
        return err;
    }
    fill_offset = 0;
    write_len   = 0;
    write_err_logged = false;
    write_fail_chunks = 0;
    consecutive_fails = 0;
    event_queue_reset();   /* 前セッションの残留イベントを捨てる */
    session_active = true;
    return 0;
}

int sd_writer_stop_session(void)
{
    if (!session_active) {
        return SD_STOP_NO_SESSION;   /* log-only モード: 保存対象なし */
    }

    event_queue_flush_current();   /* 組立中の event を確定させる */
    k_sleep(K_MSEC(20));           /* Assembler が残った event を積む猶予 */

    session_active = false;
    k_sleep(K_MSEC(20));   /* 進行中の pop/積み込み完了を軽く待つ */

    if (fill_offset > 0) {
        if (swap_buffers(SD_OP_TIMEOUT)) {
            (void)k_sem_take(&sem_write_done, K_MSEC(500));
            k_sem_give(&sem_write_done);
        }
    }

    int err = sd_run_in_writer(SD_OP_CLOSE);
    if (err != 0) {
        printk("SD: close failed %d (write_fail_chunks=%u)\n", err, write_fail_chunks);
        return err;             /* close 失敗 */
    }
    if (write_err_logged) {
        printk("SD: session had write failures (fail_chunks=%u, save incomplete)\n",
               write_fail_chunks);
        return -EIO;            /* セッション中に書込失敗があった */
    }
    return SD_STOP_SAVED;       /* 0 = 保存完了 (抜去可) */
}
