/* SD Write Buffer (ダブルバッファ) + Writer/Sync スレッド。
 *
 * 2 つの 8kB バッファを role swap:
 *   fill_idx: Assembler スレッドがここに event を書き足す
 *   write_idx: Writer スレッドが f_write で SD へ出す
 *
 * Buffer Manager (assembler_thread):
 *   event_queue_pop → fill バッファに詰める → 8kB 溜まったら swap
 *   swap 時に Writer スレッドへ sem を give
 *
 * Writer (writer_thread):
 *   sem 待ち → write バッファを f_write → 完了で fill/write swap
 *
 * Sync (sync_thread):
 *   1 秒毎に sdcard_sync() (FAT テーブル反映) */

#include "sd_writer.h"
#include "common.h"
#include "event_queue.h"
#include "sd.h"
#include "buzzer.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <errno.h>
#include <string.h>

/* 8kB 欲しいが RAM 予算 (FatFs + BLE スタック) の関係で
 * 4kB × 2 (計 8kB)。6 event ぶんが 1 バッファに入る (652B × 6 = 3912B, 60ms)。
 * SD カードの long write スパイクを吸収するためこの程度は欲しい。 */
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
    /* 前回書込完了を待つ。低電圧 SD だと write が長時間詰まるため、停止時は
     * タイムアウト付きで呼び、詰まっていたら諦めて sw_thread を固めない。 */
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

        /* event を fill バッファへコピー */
        if (fill_offset + EVENT_SIZE > SD_BUF_SIZE) {
            /* 満杯: swap (録画中は writer 完了を待つ = フロー制御) */
            (void)swap_buffers(K_FOREVER);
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

/* 連続でこの数の書込チャンクが失敗したら SD 不調とみなし計測を自動終了する。
 * 1 チャンク ~60ms 相当なので ~0.5s 分。 */
#define SD_ABORT_FAIL_THRESHOLD  8U

/* FatFs 操作 (mount/open/close) は writer_thread で実行する。
 * sw_thread/main の小スタックで fs_* を走らせると、壊れた FAT の処理で
 * スタックオーバーフロー (MPU FAULT) するため、十分なスタックの writer に集約。 */
enum sd_op { SD_OP_MOUNT, SD_OP_OPEN, SD_OP_CLOSE };
static enum sd_op      req_op;
static int             req_result;
static volatile bool   sd_op_busy;   /* writer が FatFs 操作を実行中 */
static K_SEM_DEFINE(sem_req,      0, 1);
static K_SEM_DEFINE(sem_req_done, 0, 1);

/* FatFs 操作を writer で実行し完了を待つ。低電圧の SD だと fs_close 等が
 * ドライバのリトライで ~1 分かかることがあるため、タイムアウトで打ち切って
 * 素早くアラーム通知できるようにする (writer 自体は完了まで処理を続ける)。 */
#define SD_OP_TIMEOUT  K_SECONDS(5)

static int sd_run_in_writer(enum sd_op op)
{
    if (sd_op_busy) {
        return -EBUSY;   /* 前の操作が未完了 (低電圧 SD で長時間化中) */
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
        /* 失敗毎に printk するとログ洪水で PAwR が乱れるので 1 回だけ記録。
         * ブザーは即時に鳴らさず、連続失敗が続けば計測自動終了側で鳴らす。 */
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


/* ---------------------------------------------------------
 * FAT フラッシュ方針
 *
 * 周期 fs_sync は 50-200ms ストールし、その間 writer が塞がれ event_queue が
 * 溢れて drop する (ec skip の主因)。加えて周期 sync があるとクラスタ割当時の
 * FAT 更新も SD へフラッシュされ遅い。
 *
 * → 周期 sync は廃止。fs_sync は sd_writer_stop_session → sdcard_close で
 *   計測終了時に 1 回だけ行う。これにより録画中の書込は高速 (FAT はメモリ上)、
 *   ストールが激減して drop が減る。
 * トレードオフ: 録画中に予期せぬ電源断があるとそのセッションは失われる
 *   (SW で正常終了すれば全保存)。 */


/* ---------------------------------------------------------
 * Public API
 * --------------------------------------------------------- */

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
    /* mount/open とも writer スレッドで実行 (fs_* を小スタックで走らせない)。
     * 既にマウント済みなら mount は即 return。open 可否でカード使用可を確認。 */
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
    /* 前セッションの残留イベントを捨てる (次ファイル先頭の偽ギャップ防止) */
    event_queue_reset();
    session_active = true;
    return 0;
}

int sd_writer_stop_session(void)
{
    /* SD セッションが無い (log-only モード) → 保存対象なし。
     * state.c 側で rec_stop 音にする合図として正の値を返す。 */
    if (!session_active) {
        return SD_STOP_NO_SESSION;
    }

    /* 組立中の event を先に確定させる (次 event_counter を待たない) */
    event_queue_flush_current();

    /* Assembler が残った event を pop して fill バッファに積む猶予 */
    k_sleep(K_MSEC(20));

    session_active = false;
    k_sleep(K_MSEC(20));   /* 進行中の pop/積み込み完了を軽く待つ */

    /* fill バッファの残りを flush。writer が低電圧 SD で詰まっていたら
     * タイムアウトで諦める (sw_thread を固めない)。 */
    if (fill_offset > 0) {
        if (swap_buffers(SD_OP_TIMEOUT)) {
            (void)k_sem_take(&sem_write_done, K_MSEC(500));
            k_sem_give(&sem_write_done);
        }
    }

    /* ここで初めて f_sync + fs_close (FAT/ディレクトリ確定)。close も writer で。
     * close 成功 かつ セッション中の書込エラー無し → SD へ確実保存。 */
    int err = sd_run_in_writer(SD_OP_CLOSE);
    if (err != 0) {
        printk("SD: close failed %d (write_fail_chunks=%u)\n", err, write_fail_chunks);
        return err;             /* close 失敗 (負) */
    }
    if (write_err_logged) {
        printk("SD: session had write failures (fail_chunks=%u, save incomplete)\n",
               write_fail_chunks);
        return -EIO;            /* セッション中に書込失敗があった (負) */
    }
    return SD_STOP_SAVED;       /* 0 = 保存完了 (抜去可) */
}
