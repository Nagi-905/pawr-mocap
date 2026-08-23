#ifndef LSM6DSV16X_H
#define LSM6DSV16X_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ============================================================
 * Accelerometer Full Scale
 * ============================================================ */
typedef enum {
    LSM_XL_FS_2G  = 0x0,
    LSM_XL_FS_4G  = 0x1,
    LSM_XL_FS_8G  = 0x2,
    LSM_XL_FS_16G = 0x3,
} lsm_xl_fs_t;

/* ============================================================
 * Gyroscope Full Scale
 * ============================================================ */
typedef enum {
    LSM_G_FS_125DPS  = 0x0,
    LSM_G_FS_250DPS  = 0x1,
    LSM_G_FS_500DPS  = 0x2,
    LSM_G_FS_1000DPS = 0x3,
    LSM_G_FS_2000DPS = 0x4,
    LSM_G_FS_4000DPS = 0xC,
} lsm_g_fs_t;

/* ============================================================
 * ODR (Accel/Gyro 共通コード)
 * ============================================================ */
/* datasheet Table 51 準拠 */
typedef enum {
    LSM_ODR_OFF     = 0x0,
    LSM_ODR_1_875HZ = 0x1,
    LSM_ODR_7_5HZ   = 0x2,
    LSM_ODR_15HZ    = 0x3,
    LSM_ODR_30HZ    = 0x4,
    LSM_ODR_60HZ    = 0x5,
    LSM_ODR_120HZ   = 0x6,
    LSM_ODR_240HZ   = 0x7,
    LSM_ODR_480HZ   = 0x8,   /* 500 Hz センシングに使用 */
    LSM_ODR_960HZ   = 0x9,
    LSM_ODR_1920HZ  = 0xA,
    LSM_ODR_3840HZ  = 0xB,
    LSM_ODR_7680HZ  = 0xC,
} lsm_odr_t;

/* ============================================================
 * 1 サンプル
 * ============================================================ */
typedef struct {
    int16_t ax;
    int16_t ay;
    int16_t az;
    int16_t gx;
    int16_t gy;
    int16_t gz;
} lsm_sample_t;

/* ============================================================
 * API
 * ============================================================ */

/* WHO_AM_I 確認 + Software Reset + Accel/Gyro 有効化。
 * 成功時 0、失敗時 <0。 */
int lsm6dsv16x_init(void);

/* 1 サンプル読出し (Gyro 6B + Accel 6B = 12B burst) */
int lsm6dsv16x_read_sample(lsm_sample_t *out);

/* 生バーストを 12B バッファに読む */
int lsm6dsv16x_read_burst(uint8_t *rx12);

/* ODR / FS 個別設定 */
int lsm6dsv16x_set_xl(lsm_odr_t odr, lsm_xl_fs_t fs);
int lsm6dsv16x_set_gy(lsm_odr_t odr, lsm_g_fs_t  fs);

/* WHO_AM_I 生値取得 (デバッグ用) */
int lsm6dsv16x_who_am_i(uint8_t *out);

/* ============================================================
 * LSM6DSV16X Register Map
 * Datasheet: ST DS13809
 *
 * バンク切替は FUNC_CFG_ACCESS (0x01) で行う。
 *   bit7 EMB_FUNC_REG_ACCESS  : 1 = Embedded Functions ページ
 *   bit6 SHUB_REG_ACCESS      : 1 = Sensor Hub ページ
 *   両方 0 = User Interface ページ (デフォルト)
 * ============================================================ */

/* WHO_AM_I 期待値 */
#define LSM6DSV16X_WHO_AM_I_VAL            0x70

/* ------------------------------------------------------------
 * User Interface (Main) Page
 * ------------------------------------------------------------ */
#define LSM6DSV16X_FUNC_CFG_ACCESS         0x01
#define LSM6DSV16X_PIN_CTRL                0x02
#define LSM6DSV16X_IF_CFG                  0x03
#define LSM6DSV16X_ODR_TRIG_CFG            0x06
#define LSM6DSV16X_FIFO_CTRL1              0x07
#define LSM6DSV16X_FIFO_CTRL2              0x08
#define LSM6DSV16X_FIFO_CTRL3              0x09
#define LSM6DSV16X_FIFO_CTRL4              0x0A
#define LSM6DSV16X_COUNTER_BDR_REG1        0x0B
#define LSM6DSV16X_COUNTER_BDR_REG2        0x0C
#define LSM6DSV16X_INT1_CTRL               0x0D
#define LSM6DSV16X_INT2_CTRL               0x0E
#define LSM6DSV16X_WHO_AM_I                0x0F
#define LSM6DSV16X_CTRL1                   0x10
#define LSM6DSV16X_CTRL2                   0x11
#define LSM6DSV16X_CTRL3                   0x12
#define LSM6DSV16X_CTRL4                   0x13
#define LSM6DSV16X_CTRL5                   0x14
#define LSM6DSV16X_CTRL6                   0x15
#define LSM6DSV16X_CTRL7                   0x16
#define LSM6DSV16X_CTRL8                   0x17
#define LSM6DSV16X_CTRL9                   0x18
#define LSM6DSV16X_CTRL10                  0x19
#define LSM6DSV16X_CTRL_STATUS             0x1A
#define LSM6DSV16X_FIFO_STATUS1            0x1B
#define LSM6DSV16X_FIFO_STATUS2            0x1C
#define LSM6DSV16X_ALL_INT_SRC             0x1D
#define LSM6DSV16X_STATUS_REG              0x1E

#define LSM6DSV16X_OUT_TEMP_L              0x20
#define LSM6DSV16X_OUT_TEMP_H              0x21

/* Gyroscope output (16bit little-endian) */
#define LSM6DSV16X_OUTX_L_G                0x22
#define LSM6DSV16X_OUTX_H_G                0x23
#define LSM6DSV16X_OUTY_L_G                0x24
#define LSM6DSV16X_OUTY_H_G                0x25
#define LSM6DSV16X_OUTZ_L_G                0x26
#define LSM6DSV16X_OUTZ_H_G                0x27

/* Accelerometer output (16bit little-endian) */
#define LSM6DSV16X_OUTX_L_A                0x28
#define LSM6DSV16X_OUTX_H_A                0x29
#define LSM6DSV16X_OUTY_L_A                0x2A
#define LSM6DSV16X_OUTY_H_A                0x2B
#define LSM6DSV16X_OUTZ_L_A                0x2C
#define LSM6DSV16X_OUTZ_H_A                0x2D

/* OIS / EIS 出力 */
#define LSM6DSV16X_UI_OUTX_L_G_OIS_EIS     0x2E
#define LSM6DSV16X_UI_OUTX_H_G_OIS_EIS     0x2F
#define LSM6DSV16X_UI_OUTY_L_G_OIS_EIS     0x30
#define LSM6DSV16X_UI_OUTY_H_G_OIS_EIS     0x31
#define LSM6DSV16X_UI_OUTZ_L_G_OIS_EIS     0x32
#define LSM6DSV16X_UI_OUTZ_H_G_OIS_EIS     0x33
#define LSM6DSV16X_UI_OUTX_L_A_OIS_DUALC   0x34
#define LSM6DSV16X_UI_OUTX_H_A_OIS_DUALC   0x35
#define LSM6DSV16X_UI_OUTY_L_A_OIS_DUALC   0x36
#define LSM6DSV16X_UI_OUTY_H_A_OIS_DUALC   0x37
#define LSM6DSV16X_UI_OUTZ_L_A_OIS_DUALC   0x38
#define LSM6DSV16X_UI_OUTZ_H_A_OIS_DUALC   0x39

/* AH / QVAR */
#define LSM6DSV16X_AH_QVAR_OUT_L           0x3A
#define LSM6DSV16X_AH_QVAR_OUT_H           0x3B

/* Timestamp */
#define LSM6DSV16X_TIMESTAMP0              0x40
#define LSM6DSV16X_TIMESTAMP1              0x41
#define LSM6DSV16X_TIMESTAMP2              0x42
#define LSM6DSV16X_TIMESTAMP3              0x43

#define LSM6DSV16X_UI_STATUS_REG_OIS       0x44
#define LSM6DSV16X_WAKE_UP_SRC             0x45
#define LSM6DSV16X_TAP_SRC                 0x46
#define LSM6DSV16X_D6D_SRC                 0x47
#define LSM6DSV16X_STATUS_MASTER_MAINPAGE  0x48
#define LSM6DSV16X_EMB_FUNC_STATUS_MAINPAGE 0x49
#define LSM6DSV16X_FSM_STATUS_MAINPAGE     0x4A
#define LSM6DSV16X_MLC_STATUS_MAINPAGE     0x4B

#define LSM6DSV16X_INTERNAL_FREQ_FINE      0x4F
#define LSM6DSV16X_FUNCTIONS_ENABLE        0x50
#define LSM6DSV16X_DEN                     0x51

#define LSM6DSV16X_INACTIVITY_DUR          0x54
#define LSM6DSV16X_INACTIVITY_THS          0x55
#define LSM6DSV16X_TAP_CFG0                0x56
#define LSM6DSV16X_TAP_CFG1                0x57
#define LSM6DSV16X_TAP_CFG2                0x58
#define LSM6DSV16X_TAP_THS_6D              0x59
#define LSM6DSV16X_TAP_DUR                 0x5A
#define LSM6DSV16X_WAKE_UP_THS             0x5B
#define LSM6DSV16X_WAKE_UP_DUR             0x5C
#define LSM6DSV16X_FREE_FALL               0x5D
#define LSM6DSV16X_MD1_CFG                 0x5E
#define LSM6DSV16X_MD2_CFG                 0x5F

#define LSM6DSV16X_HAODR_CFG               0x62
#define LSM6DSV16X_EMB_FUNC_CFG            0x63
#define LSM6DSV16X_UI_HANDSHAKE_CTRL       0x64
#define LSM6DSV16X_UI_SPI2_SHARED_0        0x65
#define LSM6DSV16X_UI_SPI2_SHARED_1        0x66
#define LSM6DSV16X_UI_SPI2_SHARED_2        0x67
#define LSM6DSV16X_UI_SPI2_SHARED_3        0x68
#define LSM6DSV16X_UI_SPI2_SHARED_4        0x69
#define LSM6DSV16X_UI_SPI2_SHARED_5        0x6A
#define LSM6DSV16X_CTRL_EIS                0x6B

#define LSM6DSV16X_UI_INT_OIS              0x6F
#define LSM6DSV16X_UI_CTRL1_OIS            0x70
#define LSM6DSV16X_UI_CTRL2_OIS            0x71
#define LSM6DSV16X_UI_CTRL3_OIS            0x72

#define LSM6DSV16X_X_OFS_USR               0x73
#define LSM6DSV16X_Y_OFS_USR               0x74
#define LSM6DSV16X_Z_OFS_USR               0x75

#define LSM6DSV16X_FIFO_DATA_OUT_TAG       0x78
#define LSM6DSV16X_FIFO_DATA_OUT_X_L       0x79
#define LSM6DSV16X_FIFO_DATA_OUT_X_H       0x7A
#define LSM6DSV16X_FIFO_DATA_OUT_Y_L       0x7B
#define LSM6DSV16X_FIFO_DATA_OUT_Y_H       0x7C
#define LSM6DSV16X_FIFO_DATA_OUT_Z_L       0x7D
#define LSM6DSV16X_FIFO_DATA_OUT_Z_H       0x7E

/* ------------------------------------------------------------
 * Embedded Functions Page
 * FUNC_CFG_ACCESS.EMB_FUNC_REG_ACCESS = 1
 * ------------------------------------------------------------ */
#define LSM6DSV16X_EMB_PAGE_SEL                 0x02
#define LSM6DSV16X_EMB_FUNC_EN_A                0x04
#define LSM6DSV16X_EMB_FUNC_EN_B                0x05
#define LSM6DSV16X_EMB_FUNC_EXEC_STATUS         0x07
#define LSM6DSV16X_EMB_PAGE_ADDRESS             0x08
#define LSM6DSV16X_EMB_PAGE_VALUE               0x09
#define LSM6DSV16X_EMB_FUNC_INT1                0x0A
#define LSM6DSV16X_FSM_INT1                     0x0B
#define LSM6DSV16X_MLC_INT1                     0x0D
#define LSM6DSV16X_EMB_FUNC_INT2                0x0E
#define LSM6DSV16X_FSM_INT2                     0x0F
#define LSM6DSV16X_MLC_INT2                     0x11
#define LSM6DSV16X_EMB_FUNC_STATUS              0x12
#define LSM6DSV16X_FSM_STATUS                   0x13
#define LSM6DSV16X_MLC_STATUS                   0x15
#define LSM6DSV16X_EMB_PAGE_RW                  0x17

#define LSM6DSV16X_EMB_FUNC_FIFO_EN_A           0x44
#define LSM6DSV16X_EMB_FUNC_FIFO_EN_B           0x45
#define LSM6DSV16X_FSM_ENABLE                   0x46
#define LSM6DSV16X_FSM_LONG_COUNTER_L           0x48
#define LSM6DSV16X_FSM_LONG_COUNTER_H           0x49
#define LSM6DSV16X_INT_ACK_MASK                 0x4B

#define LSM6DSV16X_FSM_OUTS1                    0x4C
#define LSM6DSV16X_FSM_OUTS2                    0x4D
#define LSM6DSV16X_FSM_OUTS3                    0x4E
#define LSM6DSV16X_FSM_OUTS4                    0x4F
#define LSM6DSV16X_FSM_OUTS5                    0x50
#define LSM6DSV16X_FSM_OUTS6                    0x51
#define LSM6DSV16X_FSM_OUTS7                    0x52
#define LSM6DSV16X_FSM_OUTS8                    0x53

#define LSM6DSV16X_SFLP_ODR                     0x5E
#define LSM6DSV16X_FSM_ODR                      0x5F
#define LSM6DSV16X_MLC_ODR                      0x60

#define LSM6DSV16X_STEP_COUNTER_L               0x62
#define LSM6DSV16X_STEP_COUNTER_H               0x63
#define LSM6DSV16X_EMB_FUNC_SRC                 0x64
#define LSM6DSV16X_EMB_FUNC_INIT_A              0x66
#define LSM6DSV16X_EMB_FUNC_INIT_B              0x67

#define LSM6DSV16X_MLC1_SRC                     0x70
#define LSM6DSV16X_MLC2_SRC                     0x71
#define LSM6DSV16X_MLC3_SRC                     0x72
#define LSM6DSV16X_MLC4_SRC                     0x73

/* ------------------------------------------------------------
 * Sensor Hub Page
 * FUNC_CFG_ACCESS.SHUB_REG_ACCESS = 1
 * ------------------------------------------------------------ */
#define LSM6DSV16X_SENSOR_HUB_1                 0x02
#define LSM6DSV16X_SENSOR_HUB_2                 0x03
#define LSM6DSV16X_SENSOR_HUB_3                 0x04
#define LSM6DSV16X_SENSOR_HUB_4                 0x05
#define LSM6DSV16X_SENSOR_HUB_5                 0x06
#define LSM6DSV16X_SENSOR_HUB_6                 0x07
#define LSM6DSV16X_SENSOR_HUB_7                 0x08
#define LSM6DSV16X_SENSOR_HUB_8                 0x09
#define LSM6DSV16X_SENSOR_HUB_9                 0x0A
#define LSM6DSV16X_SENSOR_HUB_10                0x0B
#define LSM6DSV16X_SENSOR_HUB_11                0x0C
#define LSM6DSV16X_SENSOR_HUB_12                0x0D
#define LSM6DSV16X_SENSOR_HUB_13                0x0E
#define LSM6DSV16X_SENSOR_HUB_14                0x0F
#define LSM6DSV16X_SENSOR_HUB_15                0x10
#define LSM6DSV16X_SENSOR_HUB_16                0x11
#define LSM6DSV16X_SENSOR_HUB_17                0x12
#define LSM6DSV16X_SENSOR_HUB_18                0x13

#define LSM6DSV16X_MASTER_CONFIG                0x14
#define LSM6DSV16X_SLV0_ADD                     0x15
#define LSM6DSV16X_SLV0_SUBADD                  0x16
#define LSM6DSV16X_SLV0_CONFIG                  0x17
#define LSM6DSV16X_SLV1_ADD                     0x18
#define LSM6DSV16X_SLV1_SUBADD                  0x19
#define LSM6DSV16X_SLV1_CONFIG                  0x1A
#define LSM6DSV16X_SLV2_ADD                     0x1B
#define LSM6DSV16X_SLV2_SUBADD                  0x1C
#define LSM6DSV16X_SLV2_CONFIG                  0x1D
#define LSM6DSV16X_SLV3_ADD                     0x1E
#define LSM6DSV16X_SLV3_SUBADD                  0x1F
#define LSM6DSV16X_SLV3_CONFIG                  0x20
#define LSM6DSV16X_DATAWRITE_SLV0               0x21
#define LSM6DSV16X_STATUS_MASTER                0x22

#endif /* LSM6DSV16X_REG_H */