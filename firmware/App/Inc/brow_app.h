#ifndef BROW_APP_H
#define BROW_APP_H

#include "brow_types.h"

#include <stddef.h>
#include <stdint.h>

#define BROW_FW_VERSION "1.0"

/*
 * 端口由板级代码填充。read_byte 无数据时返回 -1。
 * capture 把当前画面变成 w*h 的灰度图，成功返回 0。
 * draw 可为 NULL。kind：0 光标，1 眉头，2 眉峰，3 眉尾。
 */
typedef struct brow_port {
  void *user;
  int (*read_byte)(void *user);
  void (*write)(void *user, const uint8_t *data, size_t n);
  int (*capture)(void *user, uint8_t *gray, uint16_t w, uint16_t h);
  void (*draw)(void *user, int16_t x, int16_t y, int kind);
} brow_port_t;

typedef struct brow_app {
  brow_port_t port;
  brow_detect_cfg_t cfg;
  brow_calib_t calib;
  brow_ann_t ann;
  brow_stats_t stats;
  brow_pose_t last_pose;
  uint8_t *gray;
  uint16_t *label;
  uint32_t *queue;
  uint32_t queue_cap;
  uint16_t w;
  uint16_t h;
  brow_mode_t mode;
  uint8_t frozen;
  uint8_t have_frame;
  uint8_t running;
  uint8_t quiet;
  uint8_t use_cc;
  uint8_t flip_when_front;
  uint8_t overflow;
  uint16_t frame_div;
  uint16_t frame_i;
  uint32_t seq;
  uint32_t ann_id;
  int16_t cur_x;
  int16_t cur_y;
  char line[128];
  uint8_t line_n;
  char out[224];
} brow_app_t;

/* label/queue 在 use_cc=1 时必须能放下 w*h。这些缓冲不要放在栈上。 */
int brow_app_init(brow_app_t *app, const brow_port_t *port,
                  uint8_t *gray, uint16_t w, uint16_t h,
                  uint16_t *label, uint32_t *queue, uint32_t queue_cap);

void brow_app_banner(brow_app_t *app);
void brow_app_putc(brow_app_t *app, char ch);
void brow_app_poll(brow_app_t *app);
void brow_app_on_frame(brow_app_t *app);
int brow_app_line_running(const brow_app_t *app);

#endif
