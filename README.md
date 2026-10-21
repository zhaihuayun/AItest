# 眉片视觉工位

在 STM32N6570-DK 上拍照，给化妆眉片标正面、反面和眉头、眉峰、眉尾，再在流水线上输出坐标给机械手。

正面是毛面，反面是胶面。检测图固定 **320×240**。报文里的像素属于这张图，毫米坐标由标定系数换算。

## 电脑上先跑

```bat
python host\make_samples.py
python host\annotate_gui.py
python host\line_station.py --image dataset\images\front.pgm
python host\line_station.py --image dataset\images\front.pgm | python host\robot_sim.py
python host\run_checks.py
```

标注窗口用 Pillow。流水线发串口时再装 pyserial：

```bat
python -m pip install -r host\requirements.txt
```

`annotate_gui.py` 打开 `dataset\images` 里的图，点眉头、眉峰、眉尾，选正面或反面，保存到 `dataset\labels`。连上板子后可以取图，并把同一组点下发回去。

`line_station.py` 往标准输出打一行 `$BROW`。找到眉片时退出码是 0，没有可靠目标时退出码是 3，同时仍然输出 `side=N`，机械手必须停住。

## 报文

机械手只执行 `$BROW`。其它行忽略。校验是 `$` 和 `*` 之间字节的异或，两位大写十六进制。

```text
$BROW,序号,F或B或N,置信度,cx,cy,角度,x,y,z,转角,翻面,眉头x,眉头y,眉峰x,眉峰y,眉尾x,眉尾y,宽,高*校验
```

- `F` 正面，`B` 反面，`N` 没有可靠眉片
- `x y z` 的单位是 0.1 mm，角度单位是 0.1 度
- 角度 0 表示眉尾在眉头右边，正角度表示眉尾在图像更下方
- 默认正面朝上时 `翻面=1`，表示胶面贴着皮带，抓起后要翻面
- `side=N`、置信度低于 35、校验失败、序号卡住，机械手都保持不动
- 机械手自己要有看门狗：超过 500 ms 没有新的合法 `$BROW` 就停

标定在检测图上做三个不共线的点，输入的是毫米：

```bat
python host\calibrate.py --point 0,0,10,20 --point 160,0,50,20 --point 0,120,10,50 --out calib\line.json
```

把打印出的 `CAL ...` 发给板子。系数直接产出 0.1 mm。

板子串口命令：

```text
MODE ANNOTATE
CAP
IMG
SIDE F
CUR 80 120
MARK H
CUR 160 90
MARK A
CUR 230 120
MARK T
COMMIT
MODE LINE
RUN
STOP
CAL ax bx cx ay by cy z正面 z反面 转角偏移
TEX 8
THR 100
POLAR DARK
QUIET 1
```

`IMG` 先发 `$IMG,宽,高`，接着是紧排灰度，再发 `$IMG,END`。320×240 在 115200 波特率下大约 8 秒，只在标注时用。`RUN` 之后不要取图。

`TEX` 是斑块内部灰度的标准差。毛面高，胶面低。各拍一张看 `INFO`，把阈值放在两个数中间。

## 放进 STM32N6570-DK

不要烧录 `firmware/sim/build/brow_test.elf`，那是电脑仿真用的。把下面这些文件加进现有摄像头工程，并定义宏 `BROW_TARGET_N6`：

- `firmware/App/Inc` 里的头文件
- `firmware/App/Src` 里的 C 文件

工程里已经有 `.psram_bss`。检测缓冲大约 540 KB，放在这块外部 RAM，不要放进栈：

```c
#define BROW_PSRAM __attribute__((section(".psram_bss"))) __attribute__((aligned(32)))
BROW_PSRAM static uint8_t brow_gray[BROW_WORK_W * BROW_WORK_H];
BROW_PSRAM static uint16_t brow_label[BROW_WORK_W * BROW_WORK_H];
BROW_PSRAM static uint32_t brow_queue[BROW_WORK_W * BROW_WORK_H];
static brow_app_t brow;

brow_port_t port;
brow_n6_bind(&port);
brow_app_init(&brow, &port, brow_gray, BROW_WORK_W, BROW_WORK_H,
              brow_label, brow_queue, BROW_WORK_W * BROW_WORK_H);
brow_n6_uart_rx_start();
```

摄像头和 LCD 沿用现有初始化。主循环里在预览缓冲更新之后：

```c
brow_n6_set_preview(lcd_bg_buffer, (uint16_t)lcd_bg_area.XSize, (uint16_t)lcd_bg_area.YSize);
brow_app_poll(&brow);
if (brow_app_line_running(&brow)) {
  brow_app_on_frame(&brow);
}
```

预览是小端 RGB565。固件把它缩成 320×240 再检测。串口是原来的 USART1，115200 8N1。

接收不要用 `HAL_UART_Receive` 超时 0。在现有 `HAL_UART_RxCpltCallback` 里加上：

```c
if (huart->Instance == USART1) {
  brow_n6_on_rx_byte(rx_byte);
  HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
}
```

如果工程里还没有这个回调，再额外定义 `BROW_N6_OWN_UART_CB`。每收到 1 字节都要重新启动接收。

屏幕叠加层是 ARGB4444。要在画面上画十字，用现有的 `UTIL_LCD_DrawHLine` / `DrawVLine`，不要把 RGB565 写进前景层。

签名和烧录沿用已经跑通的餐具工程：Boot 拨码在下载时用 Dev mode，运行时用 Boot from Flash，并接 5 V 外电。应用签名参数：

```text
STM32_SigningTool_CLI.exe -s -bin Project.bin -nk -of 0x80000000 -t fsbl -hv 2.3 -o Project-trusted.bin -align
```

## 已经踩过的坑

1. 这块板只靠 ST-LINK USB 供电时，摄像头跑不起来，必须接 5 V。
2. 未签名的 bin 不能被 FSBL 引导。签名要带 `-of 0x80000000 -t fsbl -align`，文件头是 STM2。
3. Dev 模式下硬复位不会从外部 Flash 启动，串口没有输出是正常现象。
4. 不要把权重写到 XSPI1。
5. `HAL_UART_Receive` 的超时填 0 不能当非阻塞读。
6. `HAL_UART_Transmit` 的长度是 16 位，图像要按 256 字节分包。这个端口已经分包。
7. `Receive_IT` 每收到 1 字节都要再次启动，否则只会进一次中断。
8. 没检测到眉片时必须发 `side=N`，不能沿用上一帧坐标。
9. 正式联机后不要用 `printf` 和这条串口混打，机械手只认 `$BROW`。
