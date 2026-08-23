#include "ble.h"
#include "common.h"
#include "event_queue.h"
#include "state.h"
#include "sd_writer.h"
#include "debug.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/net_buf.h>

#include <errno.h>
#include <string.h>

/*
 * ==========================================================
 * PAwR Master (Advertiser + PAST sender) — mocap_adv
 * ==========================================================
 *
 * 流れ:
 *   bt_enable
 *     → bt_ext_adv_create (Non-connectable Ext Adv)
 *     → bt_le_per_adv_set_param (PAwR params: NUM_NODES slot 分)
 *     → bt_le_per_adv_start / bt_le_ext_adv_start
 *     → onboard スレッド: scan → connect → PAST → disconnect
 *   以降 10 ms 毎:
 *     pawr_data_request_cb  → subevent データを Controller に供給
 *     pawr_response_cb      → スレーブから 64B を受信 → パース
 *
 * PAST (Periodic Advertising Sync Transfer) でスレーブへ sync 情報を渡す。
 * scan-create-sync だと nRF52832 SDC が PAwR 構造 (num_subevents 等) を
 * 伝えられず num_subevents=0 になってしまうため、PAST が必須。
 */


/* ---------------------------------------------------------
 * PAwR 設定
 * --------------------------------------------------------- */

static const struct bt_le_per_adv_param per_adv_params = {
    .interval_min          = PAWR_INTERVAL_HCI,
    .interval_max          = PAWR_INTERVAL_HCI,
    .options               = 0,
    .num_subevents         = PAWR_NUM_SUBEVENTS,
    .subevent_interval     = PAWR_SUBEVENT_INTERVAL_HCI,
    .response_slot_delay   = PAWR_RESPONSE_DELAY_HCI,
    .response_slot_spacing = PAWR_RESPONSE_SLOT_SPACING_HCI,
    .num_response_slots    = NUM_NODES,
};

static struct bt_le_ext_adv *pawr_adv;


/* ---------------------------------------------------------
 * Subevent データ供給
 * --------------------------------------------------------- */

static uint16_t event_counter;
static uint8_t  subevent_backing[SUBEVENT_PAYLOAD_LEN];
static struct net_buf_simple subevent_buf;
static struct bt_le_per_adv_subevent_data_params subevent_params[PAWR_NUM_SUBEVENTS];

/* subevent payload を組み立てる。レイアウトは common.h を参照。 */
static void pack_subevent_payload(uint16_t ec, uint8_t recording)
{
    subevent_backing[0] = SUBEVENT_AD_LEN;
    subevent_backing[1] = BT_DATA_MANUFACTURER_DATA;
    subevent_backing[2] = 0x59;
    subevent_backing[3] = 0x00;
    subevent_backing[4] = (uint8_t)(ec & 0xFF);
    subevent_backing[5] = (uint8_t)(ec >> 8);
    subevent_backing[SUBEVENT_REC_FLAG_OFF] = recording;
}

static void pawr_data_request_cb(struct bt_le_ext_adv *adv,
                                 const struct bt_le_per_adv_data_request *request)
{
    ARG_UNUSED(adv);

    DBG_MARK_DATA_REQ();

    uint8_t recording = (state_current() == STATE_RECORDING) ? 1 : 0;
    pack_subevent_payload(event_counter, recording);
    net_buf_simple_init_with_data(&subevent_buf,
                                  subevent_backing,
                                  sizeof(subevent_backing));
    subevent_buf.len = SUBEVENT_PAYLOAD_LEN;

    subevent_params[0].subevent            = request->start;
    subevent_params[0].response_slot_start = 0;
    subevent_params[0].response_slot_count = NUM_NODES;
    subevent_params[0].data                = &subevent_buf;

    int err = bt_le_per_adv_set_subevent_data(pawr_adv, 1, subevent_params);
    if (err != 0) {
        printk("set_subevent_data failed: %d\n", err);
        return;
    }
    event_counter++;
}


/* ---------------------------------------------------------
 * Response 受信 (スレーブ → マスター)
 * --------------------------------------------------------- */

static uint32_t rx_count[NUM_NODES];
static uint32_t rx_miss[NUM_NODES];

/* ec 飛び (periodic event skip) の内部カウント。ホットパスに printk を置かずに
 * 欠損を測るため、応答の event_counter が連続でない分を積む。
 * 計測開始で ble_reset_stats() によりクリアされる。 */
static uint32_t rx_skip[NUM_NODES];
static uint16_t last_ec[NUM_NODES];
static bool     last_ec_valid[NUM_NODES];

static void pawr_response_cb(struct bt_le_ext_adv *adv,
                             struct bt_le_per_adv_response_info *info,
                             struct net_buf_simple *buf)
{
    ARG_UNUSED(adv);

    DBG_MARK_RESP_RECV();

    uint8_t slot = info->response_slot;

    if (slot >= NUM_NODES) {
        return;
    }

    /* event_queue へ積むのは SD セッションが実際にアクティブな時だけ。
     * SD 無しの log-only モードでは消費者 (assembler) が動かず queue が
     * 溢れて drop カウントが無意味に増えるため積まない。 */
    bool saving = sd_writer_is_active();

    if (buf == NULL) {
        /* 未応答: event_queue には積まない。未応答ノードは event finalize 時に
         * デフォルトで unresponsive マークされる (どの event かは応答側の
         * event_counter で決まるため、miss をここで積むと ec がずれる)。 */
        rx_miss[slot]++;
        return;
    }

    if (buf->len != SLAVE_PACKET_SIZE) {
        printk("RX slot %u: unexpected len %u\n", slot, buf->len);
        return;
    }

    rx_count[slot]++;

    const slave_packet_t *pkt = (const slave_packet_t *)buf->data;

    /* ec 飛びを内部カウント (printk なし)。連続でない分 = skip した periodic event。 */
    if (last_ec_valid[slot]) {
        uint16_t d = (uint16_t)(pkt->event_counter - last_ec[slot]);
        if (d > 1) {
            rx_skip[slot] += (uint32_t)(d - 1);
        }
    }
    last_ec[slot]       = pkt->event_counter;
    last_ec_valid[slot] = true;

    /* ホットパスに printk を置かない。UART 出力 (~7ms) が response コールバック
     * を塞ぎ、次の pawr_data_request を遅らせて periodic event を skip させる
     * (= ec 飛び/欠損の主因)。監視は main の 1Hz [REC] サマリ、実データは SD に。 */
    if (saving) {
        /* グループ化キーは slave が応答した実 event 番号 (pkt->event_counter)。
         * master の cur_ev_ctr は 10ms 毎の data_request で更新される共有変数で
         * 応答受信とタイミングがずれるため、これで grouping すると同 event に
         * 2 応答が乗って上書き/欠落 (~6%) や ec gap が起きる。全ノードが同じ
         * event N に対し同じ pkt->event_counter を返すのでマルチノード整合も取れる。 */
        event_queue_add_node(pkt->event_counter, slot, pkt);
    }
}

static const struct bt_le_ext_adv_cb adv_cb = {
    .pawr_data_request = pawr_data_request_cb,
    .pawr_response     = pawr_response_cb,
};


/* ---------------------------------------------------------
 * Scanner + Connection + PAST
 *
 * "HY0020-*" 名を発見したら順次 connect → PAST → disconnect。
 * onboard 済みの BLE アドレスは skip して二重接続を防ぐ。
 * --------------------------------------------------------- */

static bt_addr_le_t onboarded[NUM_NODES];   /* 一意な onboard 済みアドレス (count 用) */
static uint8_t      onboarded_count;
static struct bt_conn *cur_conn;

/* 直近 onboard した slave の再 onboard クールダウン。
 * slave は sync 確立まで ~1s 広告し続けるので、その間の再 onboard を抑止する。
 * それを過ぎて slave が広告し続けている = sync 喪失/リセットなので再 onboard する
 * (slave は sync 済みなら広告を止める実装なので、広告している=未 sync と判断)。 */
#define RE_ONBOARD_COOLDOWN_MS  3000
static bt_addr_le_t last_onboard_addr;
static int64_t      last_onboard_ms;

/* 計測中の re-onboard スキャン抑止。
 * onboard_thread は本来 while(1) で常時スキャンするが、パッシブスキャンは
 * PAwR periodic advertising と無線時間を奪い合い、subevent が送出できず
 * periodic event がスキップされる (= 保存データの ec 飛び/欠損)。
 * RECORDING 中はスキャンを止め、PAwR に無線を明け渡す。 */
static atomic_t scan_suspended;
static K_SEM_DEFINE(sem_scan_resume, 0, 1);

static bool is_onboarded(const bt_addr_le_t *addr)
{
    for (uint8_t i = 0; i < onboarded_count; i++) {
        if (bt_addr_le_eq(&onboarded[i], addr)) {
            return true;
        }
    }
    return false;
}

static void mark_onboarded(const bt_addr_le_t *addr)
{
    if (is_onboarded(addr)) {
        return;   /* 既にカウント済み (再 onboard では count を増やさない) */
    }
    if (onboarded_count >= NUM_NODES) {
        return;
    }
    bt_addr_le_copy(&onboarded[onboarded_count++], addr);
}

static bool in_reonboard_cooldown(const bt_addr_le_t *addr)
{
    return bt_addr_le_eq(addr, &last_onboard_addr) &&
           (k_uptime_get() - last_onboard_ms) < RE_ONBOARD_COOLDOWN_MS;
}

struct name_ctx {
    char name[32];
};

static bool extract_name(struct bt_data *data, void *user_data)
{
    struct name_ctx *ctx = user_data;

    if (data->type == BT_DATA_NAME_COMPLETE ||
        data->type == BT_DATA_NAME_SHORTENED) {
        size_t n = MIN(data->data_len, sizeof(ctx->name) - 1);
        memcpy(ctx->name, data->data, n);
        ctx->name[n] = '\0';
        return false;
    }
    return true;
}

static void device_found(const bt_addr_le_t *addr, int8_t rssi, uint8_t type,
                         struct net_buf_simple *ad)
{
    ARG_UNUSED(rssi);

    if (cur_conn != NULL) {
        return;
    }
    if (type != BT_GAP_ADV_TYPE_ADV_IND &&
        type != BT_GAP_ADV_TYPE_ADV_DIRECT_IND) {
        return;
    }
    if (in_reonboard_cooldown(addr)) {
        return;   /* 直近 onboard した slave の sync 確立待ち中 */
    }

    struct name_ctx ctx = { 0 };
    bt_data_parse(ad, extract_name, &ctx);

    /* "HY0020-" プレフィックス付きだけを対象 (未割当スレーブは無視) */
    if (strncmp(ctx.name, SLAVE_NAME_PREFIX, strlen(SLAVE_NAME_PREFIX)) != 0) {
        return;
    }

    char addr_str[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(addr, addr_str, sizeof(addr_str));
    printk("Found %s (%s)\n", ctx.name, addr_str);

    int err = bt_le_scan_stop();
    if (err != 0) {
        printk("scan_stop failed: %d\n", err);
        return;
    }

    err = bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN,
                            BT_LE_CONN_PARAM_DEFAULT, &cur_conn);
    if (err != 0) {
        printk("conn_create failed: %d\n", err);
        (void)bt_le_scan_start(BT_LE_SCAN_PASSIVE, device_found);
    }
}


/* ---------------------------------------------------------
 * BT_CONN_CB
 * remote_info_available が上がってから PAST を発行する
 * (Nordic の periodic_adv_rsp サンプル準拠)。
 * --------------------------------------------------------- */

static K_SEM_DEFINE(sem_remote_info, 0, 1);
static K_SEM_DEFINE(sem_disconnected, 0, 1);

static void connected_cb(struct bt_conn *conn, uint8_t err)
{
    ARG_UNUSED(conn);
    if (err != 0) {
        printk("Connect failed: 0x%02X\n", err);
        if (cur_conn) {
            bt_conn_unref(cur_conn);
            cur_conn = NULL;
        }
        return;
    }
    printk("Connected\n");
}

static void disconnected_cb(struct bt_conn *conn, uint8_t reason)
{
    ARG_UNUSED(conn);
    printk("Disconnected: 0x%02X\n", reason);
    k_sem_give(&sem_disconnected);
}

static void remote_info_available_cb(struct bt_conn *conn,
                                     struct bt_conn_remote_info *remote_info)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(remote_info);
    k_sem_give(&sem_remote_info);
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected             = connected_cb,
    .disconnected          = disconnected_cb,
    .remote_info_available = remote_info_available_cb,
};


/* ---------------------------------------------------------
 * Onboard スレッド
 * --------------------------------------------------------- */

static void onboard_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);

    while (1) {
        /* 計測中はスキャンを止めて PAwR の無線時間を確保 (欠損低減)。
         * suspend 解除 (計測終了) で sem により起こされ再開する。 */
        while (atomic_get(&scan_suspended)) {
            k_sem_take(&sem_scan_resume, K_FOREVER);
        }

        int err = bt_le_scan_start(BT_LE_SCAN_PASSIVE, device_found);
        if (err != 0 && err != -EALREADY) {
            printk("scan_start failed: %d\n", err);
            k_sleep(K_SECONDS(1));
            continue;
        }

        err = k_sem_take(&sem_remote_info, K_SECONDS(10));
        if (err != 0) {
            if (cur_conn) {
                bt_conn_disconnect(cur_conn,
                                   BT_HCI_ERR_REMOTE_USER_TERM_CONN);
                k_sem_take(&sem_disconnected, K_SECONDS(5));
                bt_conn_unref(cur_conn);
                cur_conn = NULL;
            }
            continue;
        }

        /* PAST 発行 */
        err = bt_le_per_adv_set_info_transfer(pawr_adv, cur_conn, 0);
        if (err != 0) {
            printk("PAST send failed: %d\n", err);
        } else {
            printk("PAST sent\n");
            bt_addr_le_t peer;
            bt_addr_le_copy(&peer, bt_conn_get_dst(cur_conn));
            mark_onboarded(&peer);
            /* 再 onboard クールダウン基準を更新 */
            bt_addr_le_copy(&last_onboard_addr, &peer);
            last_onboard_ms = k_uptime_get();
            state_notify_onboarded_count(onboarded_count);
        }

        /* PAST の PDU がスレーブに届き sync 確立するまで待つ */
        k_sleep(K_SECONDS(1));
        bt_conn_disconnect(cur_conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        k_sem_take(&sem_disconnected, K_SECONDS(5));

        bt_conn_unref(cur_conn);
        cur_conn = NULL;

        printk("Onboarded: %u nodes\n", onboarded_count);
    }
}

K_THREAD_DEFINE(onboard_tid, 2048, onboard_thread, NULL, NULL, NULL,
                7, 0, K_TICKS_FOREVER);

void ble_set_scan_suspended(bool suspend)
{
    if (suspend) {
        atomic_set(&scan_suspended, 1);
        (void)bt_le_scan_stop();   /* 進行中のスキャンを即停止し PAwR に無線を渡す */
    } else {
        atomic_set(&scan_suspended, 0);
        k_sem_give(&sem_scan_resume);   /* onboard_thread を起こして再開 */
    }
}


/* ---------------------------------------------------------
 * Public API
 * --------------------------------------------------------- */

int ble_init(void)
{
    int err = bt_enable(NULL);
    if (err != 0) {
        printk("bt_enable failed: %d\n", err);
        return err;
    }
    printk("Bluetooth initialized\n");

    err = bt_le_ext_adv_create(BT_LE_EXT_ADV_NCONN, &adv_cb, &pawr_adv);
    if (err != 0) {
        printk("ext_adv_create failed: %d\n", err);
        return err;
    }

    err = bt_le_per_adv_set_param(pawr_adv, &per_adv_params);
    if (err != 0) {
        printk("per_adv_set_param failed: %d\n", err);
        return err;
    }

    err = bt_le_per_adv_start(pawr_adv);
    if (err != 0) {
        printk("per_adv_start failed: %d\n", err);
        return err;
    }

    err = bt_le_ext_adv_start(pawr_adv, BT_LE_EXT_ADV_START_DEFAULT);
    if (err != 0) {
        printk("ext_adv_start failed: %d\n", err);
        return err;
    }

    printk("PAwR advertising started (nodes=%u, interval=%u ms, slot_spacing=%u us)\n",
           NUM_NODES,
           per_adv_params.interval_max * 5 / 4,
           PAWR_RESPONSE_SLOT_SPACING_US);

    k_thread_start(onboard_tid);

    state_notify_ble_ok();
    return 0;
}

uint32_t ble_rx_count(uint8_t slot)
{
    return (slot < NUM_NODES) ? rx_count[slot] : 0;
}

uint32_t ble_rx_miss(uint8_t slot)
{
    return (slot < NUM_NODES) ? rx_miss[slot] : 0;
}

uint32_t ble_rx_skip(uint8_t slot)
{
    return (slot < NUM_NODES) ? rx_skip[slot] : 0;
}

void ble_reset_stats(void)
{
    for (uint8_t i = 0; i < NUM_NODES; i++) {
        rx_count[i]      = 0;
        rx_miss[i]       = 0;
        rx_skip[i]       = 0;
        last_ec_valid[i] = false;
    }
}
