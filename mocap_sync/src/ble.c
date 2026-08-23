#include "ble.h"
#include "battery.h"
#include "buzzer.h"
#include "common.h"
#include "gpio.h"
#include "timer.h"
#include "spim.h"
#include "debug.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/services/nus.h>
#include <zephyr/net_buf.h>

#include <zephyr/settings/settings.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * ==========================================================
 * PAwR Slave (Responder) — HY0020 mocap node
 * ==========================================================
 *
 * 流れ:
 *   bt_enable
 *     → bt_ready
 *         → settings_load        (Flash から Node ID を復元)
 *         → NUS callback 登録    (スマホから "SLOT N" を受け付ける)
 *         → PAwR Sync callback 登録
 *         → PAST 受信 subscribe
 *         → Advertising 開始     (名前は "HY0020" or "HY0020-N")
 *   セットアップ (スマホから 1 回のみ):
 *     NUS で "SLOT n" 受信 → assigned_slot = n → Flash 保存 → 名前更新
 *   Master 接続:
 *     PAST → pawr_synced → subevent 0 購読
 *   以降 10 ms 周期:
 *     pawr_recv
 *       → timer_sync_to_ble
 *       → spim_sync_to_ble
 *       → 前周期 5 サンプルを 64 B パケットに組立
 *       → bt_le_per_adv_set_response_data (slot = assigned_slot)
 */


/* ---------------------------------------------------------
 * 状態
 * --------------------------------------------------------- */

static struct bt_le_per_adv_sync *pa_sync;
static bool pa_sync_ready;

/* 起動時は未割当。NUS 受信 or Flash 復元で 0..5 になる。 */
static uint8_t assigned_slot = NODE_ID_UNASSIGNED;

/* 次回 Response で送るパケット */
static uint8_t response_pkt[SLAVE_PACKET_SIZE];
static size_t  response_len;

/* パケット組立フラグ (エラー要因を Flags bit0-3 に載せる) */
static uint8_t flags_pending;


/* ---------------------------------------------------------
 * Advertising (Node ID 反映で名前を "HY0020-N" に更新)
 * --------------------------------------------------------- */

static char adv_name[16] = CONFIG_BT_DEVICE_NAME;

/* 広告状態を追跡し、二重 start / 未接続時の -ENOMEM を避ける。
 * sync 確立で広告停止、sync 喪失/未 sync 切断で再開する。 */
static bool adv_active;
static struct k_work_delayable adv_restart_work;

static int start_advertising(void)
{
    if (adv_active) {
        return 0;   /* 既に広告中 */
    }
    struct bt_data ad[] = {
        BT_DATA(BT_DATA_NAME_COMPLETE, adv_name, strlen(adv_name)),
    };

    int err = bt_le_adv_start(
        BT_LE_ADV_CONN_FAST_1,
        ad, ARRAY_SIZE(ad),
        NULL, 0);

    if (err != 0 && err != -EALREADY) {
        printk("bt_le_adv_start failed: %d (retry in 100ms)\n", err);
        /* -ENOMEM 等: 切断直後で conn がまだ解放されていない場合。少し待って再試行 */
        (void)k_work_reschedule(&adv_restart_work, K_MSEC(100));
        return err;
    }
    adv_active = true;
    printk("Advertising started (name = %s)\n", adv_name);
    return 0;
}

static void stop_advertising(void)
{
    if (!adv_active) {
        return;
    }
    (void)bt_le_adv_stop();
    adv_active = false;
}

/* 切断/sync 喪失時に少し遅延して広告を再開 (conn 解放待ち)。
 * sync 済みなら広告不要 (Master は sync 済み slave を再 onboard しない)。 */
static void adv_restart_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (!pa_sync_ready) {
        start_advertising();
    }
}

static void refresh_adv_name(void)
{
    if (assigned_slot == NODE_ID_UNASSIGNED) {
        snprintf(adv_name, sizeof(adv_name), "HY0020");
    } else {
        snprintf(adv_name, sizeof(adv_name), "HY0020-%u", assigned_slot);
    }
    bt_set_name(adv_name);
}

static void restart_advertising_with_new_name(void)
{
    refresh_adv_name();
    /* 接続中 (BT_MAX_CONN=1) の再広告は -ENOMEM になる。
     * on_disconnected が新名前で自動的に再開するのでここでは stop しない。 */
}


/* ---------------------------------------------------------
 * Flash 永続化 (Zephyr settings + NVS)
 *
 * key: "pawr/slot"  value: uint8_t
 * --------------------------------------------------------- */

static int slot_settings_set(const char *key, size_t len,
                             settings_read_cb read_cb, void *cb_arg)
{
    if (strcmp(key, "slot") != 0) {
        return -ENOENT;
    }
    if (len != sizeof(assigned_slot)) {
        return -EINVAL;
    }
    ssize_t n = read_cb(cb_arg, &assigned_slot, sizeof(assigned_slot));
    if (n < 0) {
        return (int)n;
    }
    printk("Node slot loaded from flash: %u\n", assigned_slot);
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(pawr_slot, "pawr", NULL,
                               slot_settings_set, NULL, NULL);

static void slot_save(uint8_t slot)
{
    assigned_slot = slot;
    int err = settings_save_one("pawr/slot", &slot, sizeof(slot));
    if (err != 0) {
        printk("slot save failed: %d\n", err);
    }
}

static void slot_reset(void)
{
    assigned_slot = NODE_ID_UNASSIGNED;
    (void)settings_delete("pawr/slot");
}


/* ---------------------------------------------------------
 * NUS テキストプロトコル
 *
 *   SLOT n\n   (n = 0..5)  → OK\n / NG\n
 *   SLOT R\n                → OK\n     (未割当リセット)
 *   GET\n                   → SLOT=n\n or SLOT=UNASSIGNED\n
 *   その他                  → ?\n
 * --------------------------------------------------------- */

static void nus_send(const char *s)
{
    (void)bt_nus_send(NULL, s, strlen(s));
}

static void handle_cmd(const char *line)
{
    if (strncmp(line, "SLOT ", 5) == 0) {
        const char *arg = line + 5;
        if (arg[0] == 'R' && arg[1] == '\0') {
            slot_reset();
            restart_advertising_with_new_name();
            nus_send("OK\n");
            printk("Slot reset\n");
            return;
        }
        int n = atoi(arg);
        if (n >= 0 && n <= 5) {   /* 最大ノード数 6 → slot 0..5 */
            slot_save((uint8_t)n);
            restart_advertising_with_new_name();
            nus_send("OK\n");
            printk("Slot assigned: %d\n", n);
        } else {
            nus_send("NG\n");
        }
    } else if (strcmp(line, "GET") == 0) {
        char buf[20];
        if (assigned_slot == NODE_ID_UNASSIGNED) {
            nus_send("SLOT=UNASSIGNED\n");
        } else {
            snprintf(buf, sizeof(buf), "SLOT=%u\n", assigned_slot);
            nus_send(buf);
        }
    } else {
        nus_send("?\n");
    }
}

static char rx_line[32];
static size_t rx_len;

static void nus_received_cb(struct bt_conn *conn,
                            const void *data, uint16_t len,
                            void *ctx)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(ctx);

    const char *p = data;
    for (uint16_t i = 0; i < len; i++) {
        char c = p[i];
        if (c == '\n' || c == '\r') {
            if (rx_len > 0) {
                rx_line[rx_len] = '\0';
                handle_cmd(rx_line);
                rx_len = 0;
            }
        } else if (rx_len < sizeof(rx_line) - 1) {
            rx_line[rx_len++] = c;
        } else {
            /* オーバーフロー: 破棄 */
            rx_len = 0;
        }
    }
}

static struct bt_nus_cb nus_cb = {
    .received = nus_received_cb,
};


/* ---------------------------------------------------------
 * BT_CONN_CB — Master / スマホ どちらとの接続にも使う
 * --------------------------------------------------------- */

static void on_connected(struct bt_conn *conn, uint8_t err)
{
    if (err != 0) {
        printk("Connect failed: 0x%02X\n", err);
        return;
    }
    printk("Connected\n");
    adv_active = false;   /* 接続でスタックが connectable adv を停止する */

    /* Master はこの接続経由で PAST (sync info transfer) を送ってくる。
     * この接続に対して PAST 受信をサブスクライブしておく。 */
    struct bt_le_per_adv_sync_transfer_param past = {
        .skip    = 0,
        .timeout = 1000,
        .options = BT_LE_PER_ADV_SYNC_TRANSFER_OPT_NONE,
    };
    int sub_err = bt_le_per_adv_sync_transfer_subscribe(conn, &past);
    if (sub_err != 0) {
        printk("PAST subscribe (per-conn) failed: %d\n", sub_err);
    }
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
    ARG_UNUSED(conn);
    printk("Disconnected: 0x%02X\n", reason);
    /* sync 済みなら広告不要 (Master は sync 済み slave を再 onboard しない)。
     * 未 sync (PAST 失敗等) の時だけ、conn 解放を待って再広告する。
     * 切断直後の即時 start は -ENOMEM になるので deferred。 */
    if (!pa_sync_ready) {
        (void)k_work_reschedule(&adv_restart_work, K_MSEC(100));
    }
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
};


/* ---------------------------------------------------------
 * パケット組立
 *
 * Offset  Size  Field
 * 0       2     Event Counter (LE)
 * 2       1     Node ID
 * 3       1     Flags
 * 4       60    IMUSample[5]
 * --------------------------------------------------------- */

static void build_response_packet(uint16_t event_counter)
{
    /* Flags: 保留エラーフラグ + 電池残量 bucket (bits 4-5) */
    uint8_t flags = flags_pending & 0x0F;   /* bits 0-3: error flags */
    flags |= (battery_get_bucket() << FLAGS_BATTERY_SHIFT) & FLAGS_BATTERY_MASK;

    response_pkt[0] = (uint8_t)(event_counter & 0xFF);
    response_pkt[1] = (uint8_t)(event_counter >> 8);
    response_pkt[2] = assigned_slot;
    response_pkt[3] = flags;

    int n = spim_copy_completed_samples(&response_pkt[4]);
    if (n == 0) {
        /* 計測開始直後など、5 サンプルがまだ揃わない warm-up 期間はゼロ埋め。
         * この先頭数 event (ec=0 付近) は解析時にスキップする想定 (C 案)。 */
        memset(&response_pkt[4], 0,
               IMU_SAMPLE_SIZE * SAMPLE_COUNT_PER_EVENT);
    }

    response_len   = SLAVE_PACKET_SIZE;
    flags_pending  = 0;
}


/* ---------------------------------------------------------
 * PAwR Sync callbacks
 * --------------------------------------------------------- */

/* subevent を購読するまで controller が同期する subevent は未定義 (recv info の
 * subevent が 255 になる) なので、sync 確立直後に必ず購読する。
 * 失敗した場合は pawr_recv 側でリトライする。 */
static bool subevent_subscribed;

static int subscribe_subevent(struct bt_le_per_adv_sync *sync)
{
    uint8_t subevents[1] = { 0 };   /* Master は num_subevents=1 構成 */
    struct bt_le_per_adv_sync_subevent_params sub = {
        .properties    = 0,
        .num_subevents = 1,
        .subevents     = subevents,
    };
    return bt_le_per_adv_sync_subevent(sync, &sub);
}

static void pawr_synced(
    struct bt_le_per_adv_sync *sync,
    struct bt_le_per_adv_sync_synced_info *info)
{
    pa_sync = sync;
    pa_sync_ready = true;

    printk("synced info: num_subevents=%u subevent_interval=%u "
           "rsp_slot_delay=%u rsp_slot_spacing=%u\n",
           info->num_subevents, info->subevent_interval,
           info->response_slot_delay, info->response_slot_spacing);

    int err = subscribe_subevent(sync);
    subevent_subscribed = (err == 0);
    if (err != 0) {
        printk("subevent subscribe failed: %d (will retry)\n", err);
    }

    printk("PAwR synchronized (slot %u, subevent subscribed=%d)\n",
           assigned_slot, subevent_subscribed);

    /* sync 確立したので広告は不要。停止して Master の再 onboard 対象から外れる。 */
    (void)k_work_cancel_delayable(&adv_restart_work);
    stop_advertising();

    gpio_sync_led_set(true);
    buzzer_beep_sync();
}

static void pawr_terminated(
    struct bt_le_per_adv_sync *sync,
    const struct bt_le_per_adv_sync_term_info *info)
{
    ARG_UNUSED(sync);
    printk("PAwR terminated: reason=%u\n", info->reason);
    pa_sync = NULL;
    pa_sync_ready = false;
    subevent_subscribed = false;
    gpio_sync_led_set(false);
    gpio_rec_led_set(false);   /* sync 喪失で計測 LED も消す */
    /* sync 喪失 → 再広告を再開して Master に再 onboard してもらう。 */
    (void)k_work_reschedule(&adv_restart_work, K_MSEC(100));
}

static void pawr_recv(
    struct bt_le_per_adv_sync *sync,
    const struct bt_le_per_adv_sync_recv_info *info,
    struct net_buf_simple *buf)
{
    DBG_MARK_PAWR_RECV();

    if (buf == NULL) {
        return;
    }

    /* pawr_synced での購読が失敗していた場合のリトライ */
    if (!subevent_subscribed) {
        if (subscribe_subevent(sync) == 0) {
            subevent_subscribed = true;
        }
    }

    /* Master の subevent payload から recording フラグを読む。
     * offset SUBEVENT_REC_FLAG_OFF が 1 なら計測中 (Master が SW ON)。
     * 計測中でない or slot 未割当なら、サンプリングを止めて (省電力)
     * 応答も返さない。sync は periodic train 受信で維持されるので切れない。 */
    bool recording = (buf->len > SUBEVENT_REC_FLAG_OFF) &&
                     (buf->data[SUBEVENT_REC_FLAG_OFF] != 0);

    /* 計測中 LED (P0.16): Master が RECORDING の間だけ点灯 */
    gpio_rec_led_set(recording);

    /* pawr_recv 回数カウント (診断): 計測中に受信した subevent 数を数え、
     * 計測終了時に出力する。master の [REC] rx+skip (= master が送った数) と
     * 比較して、上り(subevent 取りこぼし)か下り(応答損失)かを切り分ける。
     *   slave_recv ≈ rx+skip → subevent は届いている → 下り(応答)損失
     *   slave_recv ≈ rx      → subevent を取り逃している → 上り(sync ジッタ/干渉) */
    static uint32_t recv_count;
    static bool     was_recording;
    if (recording) {
        if (!was_recording) {
            recv_count = 0;   /* 計測開始でリセット */
        }
        recv_count++;
        was_recording = true;
    } else if (was_recording) {
        printk("PAwR recv during recording: %u\n", recv_count);
        was_recording = false;
    }

    if (assigned_slot == NODE_ID_UNASSIGNED || !recording) {
        timer_stop();   /* サンプリング停止 (次の計測開始まで) */
        return;
    }

    /* ---- 計測中: センシング境界を race なく処理 ----
     * 1) timer_stop で前サイクルの CC1 (次サンプル起動) を封じる
     * 2) spim_sync_to_ble で前サイクルの idx を確定 (>=5 なら last_good 更新)
     * 3) timer_sync_to_ble で clear + 新サイクル開始
     * この順序でないと timer 再開直後の CC1 が前サイクル idx を汚し miss 判定が狂う。 */
    timer_stop();
    spim_sync_to_ble();
    timer_sync_to_ble();

    build_response_packet(info->periodic_event_counter);

    struct bt_le_per_adv_response_params params = {
        .request_event    = info->periodic_event_counter,
        .request_subevent = info->subevent,
        .response_subevent = info->subevent,
        .response_slot    = assigned_slot,
    };

    struct net_buf_simple rsp;
    net_buf_simple_init_with_data(&rsp, response_pkt, response_len);
    rsp.len = response_len;

    DBG_MARK_RESP_SEND();
    int err = bt_le_per_adv_set_response_data(sync, &params, &rsp);
    if (err != 0) {
        static uint32_t err_count;
        if ((err_count++ % 100) == 0) {
            printk("set_response_data failed: %d (count=%u)\n", err, err_count);
        }
    }
}

static struct bt_le_per_adv_sync_cb pawr_callbacks = {
    .synced = pawr_synced,
    .term   = pawr_terminated,
    .recv   = pawr_recv,
};


/* ---------------------------------------------------------
 * Bluetooth ready
 * --------------------------------------------------------- */

static void bt_ready(int err)
{
    if (err != 0) {
        printk("Bluetooth init failed: %d\n", err);
        return;
    }
    printk("Bluetooth initialized\n");

    /* Flash から Node ID を復元 */
    err = settings_subsys_init();
    if (err != 0) {
        printk("settings_subsys_init failed: %d\n", err);
    }
    err = settings_load();
    if (err != 0) {
        printk("settings_load failed: %d\n", err);
    }

    /* slot の決定 (common.h DEBUG_FIXED_SLOT, build.ps1 -Slot / -Production):
     *   DEBUG_FIXED_SLOT >= 0 : デバッグ。その slot に強制 (NUS/flash を無視)。
     *                           flash 書込で NVS が消える環境で再設定を省くため。
     *   DEBUG_FIXED_SLOT <  0 : 本番。settings_load(flash) / NUS の割当を使う。 */
#if DEBUG_FIXED_SLOT >= 0
    assigned_slot = DEBUG_FIXED_SLOT;
    printk("DEBUG: slot forced to %u\n", assigned_slot);
#else
    printk("Slot (flash/NUS): %u\n", assigned_slot);
#endif

    refresh_adv_name();

    /* NUS callback 登録 */
    err = bt_nus_cb_register(&nus_cb, NULL);
    if (err != 0) {
        printk("nus_cb_register failed: %d\n", err);
        return;
    }

    err = bt_le_per_adv_sync_cb_register(&pawr_callbacks);
    if (err != 0) {
        printk("per_adv_sync_cb_register failed: %d\n", err);
        return;
    }

    /* PAST 受信をデフォルトでもサブスクライブ (接続前に有効化しておく)。
     * 接続毎の再サブスクライブは on_connected でも行う。 */
    struct bt_le_per_adv_sync_transfer_param past = {
        .skip    = 0,
        .timeout = 1000,
        .options = BT_LE_PER_ADV_SYNC_TRANSFER_OPT_NONE,
    };
    err = bt_le_per_adv_sync_transfer_subscribe(NULL, &past);
    if (err != 0) {
        printk("PAST subscribe (default) failed: %d\n", err);
        return;
    }

    start_advertising();
}


/* ---------------------------------------------------------
 * Public API
 * --------------------------------------------------------- */

int ble_init(void)
{
    pa_sync       = NULL;
    pa_sync_ready = false;
    response_len  = 0;
    flags_pending = 0;
    adv_active    = false;
    k_work_init_delayable(&adv_restart_work, adv_restart_handler);

    int err = bt_enable(bt_ready);
    if (err != 0) {
        printk("bt_enable failed: %d\n", err);
        return err;
    }
    return 0;
}

int ble_is_synced(void)
{
    return pa_sync_ready ? 1 : 0;
}

int ble_set_response_data(const uint8_t *data, size_t len)
{
    if (data == NULL || len > SLAVE_PACKET_SIZE) {
        return -EINVAL;
    }
    memcpy(response_pkt, data, len);
    response_len = len;
    return 0;
}
