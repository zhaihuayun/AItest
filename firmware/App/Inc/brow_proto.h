#ifndef BROW_PROTO_H
#define BROW_PROTO_H

#include "brow_types.h"

#include <stddef.h>
#include <stdint.h>

/*
 * 报文以 $ 开头，* 后跟两位大写十六进制异或校验，以 \r\n 结束。
 * 校验范围是 $ 和 * 之间的字节，不含这两个符号。
 * 机械手只执行 $BROW；side 为 N 或 conf 为 0 时必须保持不动。
 *
 * $BROW,seq,side,conf,cx,cy,ang10,x10,y10,z10,rz10,flip,hx,hy,ax,ay,tx,ty,w,h*CS
 * 长度单位 0.1 mm，角度单位 0.1 度。像素属于检测图（默认 320x240），不是原始传感器。
 */

int brow_proto_finish(char *msg, size_t cap);
int brow_proto_brow(char *dst, size_t cap, uint32_t seq, const brow_pose_t *pose,
                    uint16_t w, uint16_t h);
int brow_proto_ann(char *dst, size_t cap, uint32_t id, const brow_ann_t *ann,
                   uint16_t w, uint16_t h);
int brow_proto_selftest(void);

#endif
