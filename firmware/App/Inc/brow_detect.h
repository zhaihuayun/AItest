#ifndef BROW_DETECT_H
#define BROW_DETECT_H

#include "brow_types.h"

void brow_detect_cfg_default(brow_detect_cfg_t *cfg);

/*
 * 在灰度图里找最大的一块眉片。
 * work->label 非空时做 4 连通，丢掉灰尘；为 NULL 时把所有前景当一块。
 * 返回 0 表示调用有效（没找到眉片也返回 0，看 pose->found）。
 * 返回 -1 表示参数错误或工作缓冲不够。
 */
int brow_detect_gray(const brow_image_t *img, const brow_detect_cfg_t *cfg,
                     const brow_work_t *work, brow_pose_t *pose, brow_stats_t *stats);

int brow_detect_selftest(void);

#endif
