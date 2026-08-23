/* microSD 制御。
 * Zephyr の disk_access + FatFs を薄くラップ。
 * ファイル命名は event_%04u.bin (連番、起動時にディレクトリ走査で next 決定)。 */

#include "sd.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/storage/disk_access.h>
#include <zephyr/fs/fs.h>
#include <ff.h>

#include <string.h>
#include <stdio.h>

#define DISK_MOUNT_PT   "/SD:"
#define DISK_NAME       "SD"

static FATFS   fat_fs;
static struct fs_mount_t mp = {
    .type      = FS_FATFS,
    .fs_data   = &fat_fs,
    .mnt_point = DISK_MOUNT_PT,
};

static struct fs_file_t  cur_file;
static bool     file_open;
static bool     mounted;
static uint32_t bytes_written;
static uint16_t next_seq;


/* ---------------------------------------------------------
 * Init / mount
 * --------------------------------------------------------- */

static int scan_next_seq(void)
{
    struct fs_dir_t dir;
    fs_dir_t_init(&dir);
    int err = fs_opendir(&dir, DISK_MOUNT_PT);
    if (err != 0) {
        printk("SD: opendir failed: %d\n", err);
        return err;
    }

    uint16_t max_seq = 0;
    for (;;) {
        struct fs_dirent ent;
        err = fs_readdir(&dir, &ent);
        if (err != 0 || ent.name[0] == '\0') {
            break;
        }
        /* event_NNNN.bin 形式のみを対象 */
        unsigned int n;
        if (sscanf(ent.name, "event_%u.bin", &n) == 1) {
            if (n < 10000 && (uint16_t)n >= max_seq) {
                max_seq = (uint16_t)n + 1;
            }
        }
    }
    fs_closedir(&dir);
    next_seq = max_seq;
    printk("SD: next seq = %u\n", next_seq);
    return 0;
}

int sdcard_init(void)
{
    /* 既にマウント済みなら何もしない (計測開始毎に再呼び出しされる) */
    if (mounted) {
        return 0;
    }

    /* disk_access は sdhc-spi-slot DT ノードから "SD" 名で登録される */
    uint64_t sectors = 0;
    uint32_t sec_size = 0;

    int err = disk_access_init(DISK_NAME);
    if (err != 0) {
        printk("SD: disk_access_init failed: %d (card missing?)\n", err);
        return err;
    }
    if (disk_access_ioctl(DISK_NAME, DISK_IOCTL_GET_SECTOR_COUNT, &sectors) == 0 &&
        disk_access_ioctl(DISK_NAME, DISK_IOCTL_GET_SECTOR_SIZE,  &sec_size) == 0) {
        printk("SD: %llu sectors x %u B = %llu MB\n",
               sectors, sec_size, (sectors * sec_size) >> 20);
    }

    err = fs_mount(&mp);
    if (err != 0) {
        printk("SD: fs_mount failed: %d\n", err);
        return err;
    }
    mounted = true;
    printk("SD: mounted at %s\n", DISK_MOUNT_PT);

    (void)scan_next_seq();
    return 0;
}

bool sdcard_is_mounted(void) { return mounted; }


/* ---------------------------------------------------------
 * File open / close / write / sync
 * --------------------------------------------------------- */

int sdcard_open_next(void)
{
    if (!mounted) return -ENODEV;
    if (file_open) sdcard_close();

    char path[48];
    snprintf(path, sizeof(path), DISK_MOUNT_PT "/event_%04u.bin", next_seq);

    fs_file_t_init(&cur_file);
    int err = fs_open(&cur_file, path, FS_O_CREATE | FS_O_WRITE);
    if (err != 0) {
        printk("SD: open %s failed: %d\n", path, err);
        return err;
    }
    file_open = true;
    bytes_written = 0;
    printk("SD: opened %s (seq %u)\n", path, next_seq);
    next_seq++;
    return 0;
}

int sdcard_write(const uint8_t *data, size_t len)
{
    if (!file_open) return -ENOENT;
    ssize_t n = fs_write(&cur_file, data, len);
    if (n < 0) {
        /* ここでは printk しない (sd_writer 側で 1 回だけ報告)。
         * 失敗毎に printk するとログ洪水で PAwR が乱れる。 */
        return (int)n;
    }
    bytes_written += (uint32_t)n;
    return (int)n;
}

int sdcard_sync(void)
{
    if (!file_open) return 0;
    int err = fs_sync(&cur_file);
    if (err != 0) {
        printk("SD: sync failed: %d\n", err);
    }
    return err;
}

int sdcard_close(void)
{
    if (!file_open) return 0;
    (void)fs_sync(&cur_file);
    int err = fs_close(&cur_file);
    if (err != 0) {
        printk("SD: close failed: %d\n", err);
    } else {
        printk("SD: closed (%u bytes written)\n", bytes_written);
    }
    file_open = false;
    return err;
}

uint32_t sdcard_bytes_written(void) { return bytes_written; }
