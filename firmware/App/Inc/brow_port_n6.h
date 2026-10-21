#ifndef BROW_PORT_N6_H
#define BROW_PORT_N6_H

#include "brow_app.h"

#define BROW_WORK_W 320
#define BROW_WORK_H 240

/*
 * 预览缓冲是 DCMIPP 显示管线的小端 RGB565（lcd_bg_buffer）。
 * 检测图固定为 BROW_WORK_W x BROW_WORK_H，标定要在这张图的坐标系里做。
 * 调用 brow_n6_set_preview 之后，capture 才会成功。
 */
void brow_n6_set_preview(const uint8_t *rgb565, uint16_t w, uint16_t h);
void brow_n6_on_rx_byte(uint8_t byte);
void brow_n6_bind(brow_port_t *port);
int brow_n6_ring_selftest(void);

#ifdef BROW_TARGET_N6
/* 在 USART1 初始化之后调用一次。每收到 1 字节，回调里会再次启动接收。 */
void brow_n6_uart_rx_start(void);
#endif

#endif
