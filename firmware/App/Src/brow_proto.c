#include "brow_proto.h"

#include <stdio.h>
#include <string.h>

static uint8_t crc_of(const char *msg)
{
  uint8_t crc = 0;
  size_t i;
  for (i = 1; msg[i] != '\0'; i++) {
    crc = (uint8_t)(crc ^ (uint8_t)msg[i]);
  }
  return crc;
}

int brow_proto_finish(char *msg, size_t cap)
{
  size_t len;
  int wrote;
  uint8_t crc;

  if (msg == 0 || cap < 8u || msg[0] != '$') {
    return -1;
  }
  len = strlen(msg);
  if (len < 2u || cap < len + 6u) {
    return -1;
  }
  crc = crc_of(msg);
  wrote = snprintf(msg + len, cap - len, "*%02X\r\n", crc);
  if (wrote != 5) {
    return -1;
  }
  return (int)(len + 5u);
}

static char side_char(brow_side_t side)
{
  if (side == BROW_SIDE_FRONT) {
    return 'F';
  }
  if (side == BROW_SIDE_BACK) {
    return 'B';
  }
  return 'N';
}

int brow_proto_brow(char *dst, size_t cap, uint32_t seq, const brow_pose_t *pose,
                    uint16_t w, uint16_t h)
{
  brow_pose_t z;
  const brow_pose_t *p = pose;
  int n;

  if (dst == 0 || pose == 0) {
    return -1;
  }
  if (!pose->found || pose->side == BROW_SIDE_NONE) {
    memset(&z, 0, sizeof z);
    z.side = BROW_SIDE_NONE;
    p = &z;
  }
  n = snprintf(dst, cap,
               "$BROW,%lu,%c,%u,%d,%d,%d,%d,%d,%d,%d,%u,%d,%d,%d,%d,%d,%d,%u,%u",
               (unsigned long)seq, side_char(p->side), (unsigned)p->confidence,
               (int)p->cx, (int)p->cy, (int)p->ang_deg10,
               (int)p->x_mm10, (int)p->y_mm10, (int)p->z_mm10, (int)p->rz_deg10,
               (unsigned)p->flip,
               (int)p->head.x, (int)p->head.y, (int)p->arch.x, (int)p->arch.y,
               (int)p->tail.x, (int)p->tail.y, (unsigned)w, (unsigned)h);
  if (n < 0 || (size_t)n >= cap) {
    return -1;
  }
  return brow_proto_finish(dst, cap);
}

int brow_proto_ann(char *dst, size_t cap, uint32_t id, const brow_ann_t *ann,
                   uint16_t w, uint16_t h)
{
  int n;
  if (dst == 0 || ann == 0) {
    return -1;
  }
  n = snprintf(dst, cap, "$ANN,%lu,%c,%d,%d,%d,%d,%d,%d,%u,%u",
               (unsigned long)id, side_char(ann->side),
               (int)ann->head.x, (int)ann->head.y,
               (int)ann->arch.x, (int)ann->arch.y,
               (int)ann->tail.x, (int)ann->tail.y,
               (unsigned)w, (unsigned)h);
  if (n < 0 || (size_t)n >= cap) {
    return -1;
  }
  return brow_proto_finish(dst, cap);
}

int brow_proto_selftest(void)
{
  char msg[32];
  memcpy(msg, "$A", 3);
  if (brow_proto_finish(msg, sizeof msg) < 0) {
    return -1;
  }
  if (strcmp(msg, "$A*41\r\n") != 0) {
    return -1;
  }
  return 0;
}
