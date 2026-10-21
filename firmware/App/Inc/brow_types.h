/**
 * 化妆眉片视觉：板上和测试程序共用的数据类型。
 * 正面 = 毛面（装饰面朝向相机），反面 = 胶面朝向相机。
 * 像素坐标原点在左上角，x 向右，y 向下。
 */
#ifndef BROW_TYPES_H
#define BROW_TYPES_H

#include <stdint.h>

typedef enum {
  BROW_SIDE_NONE = 0,
  BROW_SIDE_FRONT = 1,
  BROW_SIDE_BACK = 2
} brow_side_t;

typedef enum {
  BROW_POLAR_DARK = 0, /* 眉片比皮带暗 */
  BROW_POLAR_LIGHT = 1 /* 眉片比皮带亮 */
} brow_polar_t;

typedef enum {
  BROW_OK = 0,
  BROW_REJECT_EMPTY = 1,
  BROW_REJECT_AREA = 2,
  BROW_REJECT_SHAPE = 3,
  BROW_REJECT_CONF = 4,
  BROW_REJECT_WORK = 5
} brow_reject_t;

typedef enum {
  BROW_MODE_ANNOTATE = 0,
  BROW_MODE_LINE = 1
} brow_mode_t;

typedef struct {
  int16_t x;
  int16_t y;
} brow_point_t;

typedef struct {
  const uint8_t *gray;
  uint16_t w;
  uint16_t h;
  uint16_t stride; /* 0 表示等于 w，灰度图按行紧密排列 */
} brow_image_t;

typedef struct {
  uint8_t found;
  brow_side_t side;
  uint8_t confidence; /* 0..99 */
  brow_point_t head;  /* 眉头，较厚的一端 */
  brow_point_t arch;  /* 眉峰 */
  brow_point_t tail;  /* 眉尾 */
  int16_t cx;
  int16_t cy;
  int16_t ang_deg10; /* 眉头指向眉尾，0.1 度。0=眉尾在右侧，正角度=眉尾在图像更下方 */
  int16_t x_mm10;    /* 0.1 mm，由标定系数产出 */
  int16_t y_mm10;
  int16_t z_mm10;
  int16_t rz_deg10;
  uint8_t flip; /* 1=建议机械手翻面，默认仅正面朝上时置位 */
  uint32_t area;
} brow_pose_t;

typedef struct {
  uint32_t area;
  int16_t elong10; /* 长宽比 * 10 */
  int16_t tex10;   /* 斑块灰度标准差 * 10，毛面高、胶面低 */
  int16_t reason;  /* brow_reject_t */
} brow_stats_t;

typedef struct {
  brow_side_t side;
  brow_point_t head;
  brow_point_t arch;
  brow_point_t tail;
} brow_ann_t;

typedef struct {
  uint8_t thresh;
  brow_polar_t polar;
  uint32_t min_area;
  float min_elong;
  float front_tex_min;
  uint8_t min_conf;
} brow_detect_cfg_t;

typedef struct {
  float ax, bx, cx; /* x_mm10 = ax*px + bx*py + cx */
  float ay, by, cy;
  float z_front_mm10;
  float z_back_mm10;
  float rz_offset_deg10;
} brow_calib_t;

typedef struct {
  uint16_t *label; /* w*h，连通域编号，不用连通域时可为 NULL */
  uint32_t *queue; /* 至少 w*h */
  uint32_t queue_cap;
} brow_work_t;

#endif
