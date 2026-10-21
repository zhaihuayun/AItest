#ifndef BROW_IMAGE_H
#define BROW_IMAGE_H

#include "brow_types.h"

#include <stddef.h>
#include <stdint.h>

/* STM32 小端 RGB565：低字节在前。白=255，黑=0。 */
uint8_t brow_rgb565_to_gray(uint16_t pixel);

/* 最近邻缩小。失败返回 -1。 */
int brow_load_rgb565(const uint8_t *src, uint16_t src_w, uint16_t src_h,
                     uint8_t *dst, uint16_t dst_w, uint16_t dst_h);

/* 在 RGB565 缓冲上画十字，供冻结画面叠加。越界的点忽略。 */
void brow_draw_marker_rgb565(uint8_t *rgb565, uint16_t w, uint16_t h,
                             int16_t x, int16_t y, uint16_t color);

int brow_image_selftest(void);

#endif
