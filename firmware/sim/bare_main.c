#include <stddef.h>
#include <stdint.h>

#include "brow_app.h"
#include "brow_calib.h"
#include "brow_detect.h"
#include "brow_image.h"
#include "brow_port_n6.h"
#include "brow_proto.h"

#define SAMPLE_W 320
#define SAMPLE_H 240
#define SAMPLE_N ((uint32_t)SAMPLE_W * (uint32_t)SAMPLE_H)

extern const uint8_t _binary_front_raw_start[];
extern const uint8_t _binary_front_raw_end[];
extern const uint8_t _binary_back_raw_start[];
extern const uint8_t _binary_back_raw_end[];
extern const uint8_t _binary_blank_raw_start[];
extern const uint8_t _binary_blank_raw_end[];
extern const uint8_t _binary_round_raw_start[];
extern const uint8_t _binary_round_raw_end[];
extern const uint8_t _binary_dust_raw_start[];
extern const uint8_t _binary_dust_raw_end[];

typedef struct {
  uint32_t magic;
  int32_t code;
  int32_t cx;
  int32_t cy;
  int32_t side;
  int32_t found;
  int32_t hx;
  int32_t hy;
  int32_t ax;
  int32_t ay;
  int32_t tx;
  int32_t ty;
  int32_t tex10;
  int32_t flip;
  int32_t conf;
  int32_t x_mm10;
  int32_t area;
  int32_t elong10;
  int32_t ann_ok;
  int32_t z_mm10;
} brow_test_out_t;

_Static_assert(sizeof(brow_test_out_t) == 80, "g_out layout");

__attribute__((used)) volatile brow_test_out_t g_out;

__attribute__((used, noinline)) void brow_test_done(void)
{
  for (;;) {
  }
}

static uint32_t sample_n(const uint8_t *start, const uint8_t *end)
{
  return (uint32_t)(end - start);
}

static int detect_sample(const uint8_t *gray, brow_pose_t *pose, brow_stats_t *stats,
                         uint16_t *label, uint32_t *queue)
{
  brow_image_t img;
  brow_detect_cfg_t cfg;
  brow_work_t work;
  img.gray = gray;
  img.w = SAMPLE_W;
  img.h = SAMPLE_H;
  img.stride = SAMPLE_W;
  brow_detect_cfg_default(&cfg);
  work.label = label;
  work.queue = queue;
  work.queue_cap = SAMPLE_N;
  return brow_detect_gray(&img, &cfg, &work, pose, stats);
}

static int geom_brow(const brow_pose_t *pose, const brow_stats_t *stats, int want_front)
{
  if (!pose->found || stats->reason != BROW_OK) {
    return -1;
  }
  if (want_front) {
    if (pose->side != BROW_SIDE_FRONT || stats->tex10 < 80) {
      return -1;
    }
  } else if (pose->side != BROW_SIDE_BACK || stats->tex10 > 20) {
    return -1;
  }
  if (!(pose->head.x + 40 < pose->tail.x)) {
    return -1;
  }
  if (!(pose->arch.y + 8 < pose->head.y && pose->arch.y + 8 < pose->tail.y)) {
    return -1;
  }
  if (pose->cx < 100 || pose->cx > 220 || pose->cy < 90 || pose->cy > 150) {
    return -1;
  }
  return 0;
}

typedef struct {
  const uint8_t *src;
  uint32_t src_n;
  uint8_t *log;
  uint32_t log_len;
  uint32_t log_cap;
} port_mem_t;

static int mem_read(void *user)
{
  (void)user;
  return -1;
}

static void mem_write(void *user, const uint8_t *data, size_t n)
{
  port_mem_t *mem = (port_mem_t *)user;
  uint32_t i;
  for (i = 0; i < n && mem->log_len < mem->log_cap; i++) {
    mem->log[mem->log_len++] = data[i];
  }
}

static int mem_capture(void *user, uint8_t *gray, uint16_t w, uint16_t h)
{
  port_mem_t *mem = (port_mem_t *)user;
  uint32_t i;
  uint32_t n = (uint32_t)w * (uint32_t)h;
  if (n != mem->src_n) {
    return -1;
  }
  for (i = 0; i < n; i++) {
    gray[i] = mem->src[i];
  }
  return 0;
}

static int log_find(const port_mem_t *mem, const char *text)
{
  uint32_t n = 0;
  uint32_t i;
  while (text[n] != '\0') {
    n++;
  }
  if (n == 0 || mem->log_len < n) {
    return 0;
  }
  for (i = 0; i + n <= mem->log_len; i++) {
    uint32_t k;
    for (k = 0; k < n; k++) {
      if (mem->log[i + k] != (uint8_t)text[k]) {
        break;
      }
    }
    if (k == n) {
      return 1;
    }
  }
  return 0;
}

static void remember(const brow_pose_t *pose, const brow_stats_t *stats)
{
  g_out.cx = pose->cx;
  g_out.cy = pose->cy;
  g_out.side = (int32_t)pose->side;
  g_out.found = pose->found;
  g_out.hx = pose->head.x;
  g_out.hy = pose->head.y;
  g_out.ax = pose->arch.x;
  g_out.ay = pose->arch.y;
  g_out.tx = pose->tail.x;
  g_out.ty = pose->tail.y;
  g_out.tex10 = stats->tex10;
  g_out.flip = pose->flip;
  g_out.conf = pose->confidence;
  g_out.x_mm10 = pose->x_mm10;
  g_out.area = (int32_t)pose->area;
  g_out.elong10 = stats->elong10;
  g_out.z_mm10 = pose->z_mm10;
}

static int run_all(void)
{
  static uint8_t gray[SAMPLE_N];
  static uint16_t label[SAMPLE_N];
  static uint32_t queue[SAMPLE_N];
  static uint8_t logbuf[SAMPLE_N + 512u];
  brow_pose_t pose;
  brow_stats_t stats;
  brow_calib_t calib;
  port_mem_t mem;
  brow_port_t port;
  brow_app_t app;
  brow_pose_t direct;
  uint8_t preview[8];
  uint8_t small[1];
  const char *ann_prefix = "$ANN,1,F,80,120,160,90,230,120,320,240*";

  if (brow_image_selftest() != 0) {
    return 1;
  }
  if (brow_proto_selftest() != 0) {
    return 2;
  }
  if (brow_n6_ring_selftest() != 0) {
    return 3;
  }
  if (brow_detect_selftest() != 0) {
    return 4;
  }
  if (sample_n(_binary_front_raw_start, _binary_front_raw_end) != SAMPLE_N ||
      sample_n(_binary_back_raw_start, _binary_back_raw_end) != SAMPLE_N ||
      sample_n(_binary_blank_raw_start, _binary_blank_raw_end) != SAMPLE_N ||
      sample_n(_binary_round_raw_start, _binary_round_raw_end) != SAMPLE_N ||
      sample_n(_binary_dust_raw_start, _binary_dust_raw_end) != SAMPLE_N) {
    return 5;
  }

  if (detect_sample(_binary_front_raw_start, &pose, &stats, label, queue) != 0) {
    return 6;
  }
  brow_calib_default(&calib);
  if (pose.found) {
    brow_calib_apply(&calib, &pose, 1);
  }
  remember(&pose, &stats);
  if (geom_brow(&pose, &stats, 1) != 0 || pose.flip != 1 || pose.z_mm10 != 50) {
    return 6;
  }
  direct = pose;

  if (detect_sample(_binary_back_raw_start, &pose, &stats, label, queue) != 0) {
    return 7;
  }
  if (pose.found) {
    brow_calib_apply(&calib, &pose, 1);
  }
  if (geom_brow(&pose, &stats, 0) != 0 || pose.flip != 0 || pose.z_mm10 != 80) {
    return 7;
  }

  if (detect_sample(_binary_blank_raw_start, &pose, &stats, label, queue) != 0) {
    return 8;
  }
  if (pose.found || stats.reason != BROW_REJECT_EMPTY) {
    return 8;
  }

  if (detect_sample(_binary_round_raw_start, &pose, &stats, label, queue) != 0) {
    return 9;
  }
  if (pose.found || stats.reason != BROW_REJECT_SHAPE) {
    return 9;
  }

  if (detect_sample(_binary_dust_raw_start, &pose, &stats, label, queue) != 0) {
    return 10;
  }
  if (pose.found) {
    brow_calib_apply(&calib, &pose, 1);
  }
  if (geom_brow(&pose, &stats, 1) != 0 || pose.cx < 120 || pose.head.x < 50) {
    return 10;
  }

  mem.src = _binary_front_raw_start;
  mem.src_n = SAMPLE_N;
  mem.log = logbuf;
  mem.log_len = 0;
  mem.log_cap = (uint32_t)sizeof logbuf;
  port.user = &mem;
  port.read_byte = mem_read;
  port.write = mem_write;
  port.capture = mem_capture;
  port.draw = 0;
  if (brow_app_init(&app, &port, gray, SAMPLE_W, SAMPLE_H, label, queue, SAMPLE_N) != 0) {
    return 11;
  }
  brow_app_putc(&app, 'S');
  brow_app_putc(&app, 'I');
  brow_app_putc(&app, 'D');
  brow_app_putc(&app, 'E');
  brow_app_putc(&app, ' ');
  brow_app_putc(&app, 'F');
  brow_app_putc(&app, '\n');
  {
    const char *cmds =
      "CUR 80 120\nMARK H\nCUR 160 90\nMARK A\nCUR 230 120\nMARK T\nCOMMIT\n"
      "CAP\nIMG\n"
      "CAL 10 0 0 0 10 0 11 22 0\n"
      "DETECT\n";
    const char *p;
    for (p = cmds; *p != '\0'; p++) {
      brow_app_putc(&app, *p);
    }
  }
  g_out.ann_ok = log_find(&mem, ann_prefix) ? 1 : 0;
  if (!g_out.ann_ok) {
    return 11;
  }
  if (!log_find(&mem, "$IMG,320,240\r\n")) {
    return 12;
  }
  {
    uint32_t i;
    uint32_t at = 0;
    const char *hdr = "$IMG,320,240\r\n";
    uint32_t hn = 14;
    int found_at = -1;
    for (i = 0; i + hn <= mem.log_len; i++) {
      uint32_t k;
      for (k = 0; k < hn; k++) {
        if (mem.log[i + k] != (uint8_t)hdr[k]) {
          break;
        }
      }
      if (k == hn) {
        found_at = (int)i;
        break;
      }
    }
    if (found_at < 0) {
      return 12;
    }
    at = (uint32_t)found_at + hn;
    if (at + SAMPLE_N + 10u > mem.log_len) {
      return 12;
    }
    for (i = 0; i < SAMPLE_N; i++) {
      if (mem.log[at + i] != _binary_front_raw_start[i]) {
        return 12;
      }
    }
  }
  if (!app.last_pose.found || app.last_pose.x_mm10 != (int16_t)(10 * direct.cx) ||
      app.last_pose.z_mm10 != 11 || app.last_pose.cx != direct.cx) {
    g_out.x_mm10 = app.last_pose.x_mm10;
    g_out.z_mm10 = app.last_pose.z_mm10;
    g_out.cx = app.last_pose.cx;
    return 13;
  }

  preview[0] = 0xFF; preview[1] = 0xFF;
  preview[2] = 0xFF; preview[3] = 0xFF;
  preview[4] = 0xFF; preview[5] = 0xFF;
  preview[6] = 0xFF; preview[7] = 0xFF;
  brow_n6_set_preview(preview, 2, 2);
  brow_n6_bind(&port);
  if (port.capture == 0 || port.capture(0, small, 1, 1) != 0 || small[0] != 255u) {
    return 14;
  }
  brow_n6_set_preview(0, 0, 0);
  if (port.capture(0, small, 1, 1) == 0) {
    return 14;
  }
  return 0;
}

int main(void)
{
  int code = run_all();
  g_out.code = code;
  g_out.magic = 0xB2006F6Bu;
  brow_test_done();
  return 0;
}
