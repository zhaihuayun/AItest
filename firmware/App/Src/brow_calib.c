#include "brow_calib.h"

#include <math.h>

static int16_t clamp16_from_float(float v)
{
  if (v >= 32767.f) {
    return 32767;
  }
  if (v <= -32768.f) {
    return -32768;
  }
  return (int16_t)lroundf(v);
}

void brow_calib_default(brow_calib_t *calib)
{
  calib->ax = 2.5f;
  calib->bx = 0.f;
  calib->cx = 0.f;
  calib->ay = 0.f;
  calib->by = 2.5f;
  calib->cy = 0.f;
  calib->z_front_mm10 = 50.f;
  calib->z_back_mm10 = 80.f;
  calib->rz_offset_deg10 = 0.f;
}

void brow_calib_apply(const brow_calib_t *calib, brow_pose_t *pose, int flip_when_front)
{
  int rz;
  float z;

  pose->x_mm10 = clamp16_from_float(calib->ax * (float)pose->cx +
                                    calib->bx * (float)pose->cy + calib->cx);
  pose->y_mm10 = clamp16_from_float(calib->ay * (float)pose->cx +
                                    calib->by * (float)pose->cy + calib->cy);
  z = (pose->side == BROW_SIDE_BACK) ? calib->z_back_mm10 : calib->z_front_mm10;
  pose->z_mm10 = clamp16_from_float(z);
  rz = (int)pose->ang_deg10 + (int)lroundf(calib->rz_offset_deg10);
  while (rz > 1800) {
    rz -= 3600;
  }
  while (rz < -1800) {
    rz += 3600;
  }
  pose->rz_deg10 = (int16_t)rz;
  pose->flip = (flip_when_front && pose->side == BROW_SIDE_FRONT) ? 1u : 0u;
}
