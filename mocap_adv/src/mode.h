#ifndef MODE_H
#define MODE_H

/* デバッグモードの mode 選択 UI。SW 押下起動時に main から 1 回だけ呼ぶ。
 * 長押しで確定するまでブロックし、選ばれた mode (0..3) を返す。 */

int mode_select(void);

#endif
