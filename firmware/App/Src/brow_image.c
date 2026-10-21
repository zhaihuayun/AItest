#include "brow_image.h"

#include <string.h>

uint8_t brow_rgb565_to_gray(uint16_t pixel)
{
  uint8_t r5 = (uint8_t)((pixel >> 11) & 0x1Fu);
  uint8_t g6 = (uint8_t)((pixel >> 5) & 0x3Fu);
  uint8_t b5 = (uint8_t)(pixel & 0x1Fu);
  uint8_t r = (uint8_t)((r5 << 3) | (r5 >> 2));
  uint8_t g = (uint8_t)((g6 << 2) | (g6 >> 4));
  uint8_t b = (uint8_t)((b5 << 3) | (b5 >> 2));
  return (uint8_t)((r * 76u + g * 150u + b * 30u) >> 8);
}

int brow_load_rgb565(const uint8_t *src, uint16_t src_w, uint16_t src_h,
                     uint8_t *dst, uint16_t dst_w, uint16_t dst_h)
{
  uint16_t y;
  if (src == 0 || dst == 0 || src_w == 0 || src_h == 0 || dst_w == 0 || dst_h == 0) {
    return -1;
  }
  for (y = 0; y < dst_h; y++) {
    uint16_t sy = (uint16_t)(((uint32_t)y * src_h) / dst_h);
    uint16_t x;
    for (x = 0; x < dst_w; x++) {
      uint16_t sx = (uint16_t)(((uint32_t)x * src_w) / dst_w);
      uint32_t i = ((uint32_t)sy * src_w + sx) * 2u;
      uint16_t pixel = (uint16_t)src[i] | (uint16_t)((uint16_t)src[i + 1] << 8);
      dst[(uint32_t)y * dst_w + x] = brow_rgb565_to_gray(pixel);
    }
  }
  return 0;
}

void brow_draw_marker_rgb565(uint8_t *rgb565, uint16_t w, uint16_t h,
                             int16_t x, int16_t y, uint16_t color)
{
  int16_t d;
  if (rgb565 == 0 || w == 0 || h == 0) {
    return;
  }
  for (d = -5; d <= 5; d++) {
    int16_t xs[2];
    int16_t ys[2];
    int k;
    xs[0] = (int16_t)(x + d);
    ys[0] = y;
    xs[1] = x;
    ys[1] = (int16_t)(y + d);
    for (k = 0; k < 2; k++) {
      uint32_t i;
      if (xs[k] < 0 || ys[k] < 0 || xs[k] >= (int16_t)w || ys[k] >= (int16_t)h) {
        continue;
      }
      i = ((uint32_t)ys[k] * w + (uint32_t)xs[k]) * 2u;
      rgb565[i] = (uint8_t)(color & 0xFFu);
      rgb565[i + 1] = (uint8_t)(color >> 8);
    }
  }
}

int brow_image_selftest(void)
{
  uint8_t src[8];
  uint8_t dst[1];
  uint8_t frame[11 * 11 * 2];
  uint32_t center;

  if (brow_rgb565_to_gray(0xFFFFu) != 255u) {
    return -1;
  }
  if (brow_rgb565_to_gray(0x0000u) != 0u) {
    return -1;
  }
  if (brow_rgb565_to_gray(0xF800u) != 75u) {
    return -1;
  }

  src[0] = 0xFF; src[1] = 0xFF;
  src[2] = 0xFF; src[3] = 0xFF;
  src[4] = 0xFF; src[5] = 0xFF;
  src[6] = 0xFF; src[7] = 0xFF;
  if (brow_load_rgb565(src, 2, 2, dst, 1, 1) != 0 || dst[0] != 255u) {
    return -1;
  }
  if (brow_load_rgb565(0, 2, 2, dst, 1, 1) == 0) {
    return -1;
  }

  memset(frame, 0, sizeof frame);
  brow_draw_marker_rgb565(frame, 11, 11, 5, 5, 0xF800u);
  center = (5u * 11u + 5u) * 2u;
  if (frame[center] != 0x00u || frame[center + 1] != 0xF8u) {
    return -1;
  }
  return 0;
}
