#ifndef BROW_CALIB_H
#define BROW_CALIB_H

#include "brow_types.h"

void brow_calib_default(brow_calib_t *calib);

/* 只在 pose->found 为 1 时调用。flip_when_front=1 时，正面朝上会把 flip 置 1。 */
void brow_calib_apply(const brow_calib_t *calib, brow_pose_t *pose, int flip_when_front);

#endif
