#include "brow_port_n6.h"

#include "brow_image.h"

#define BROW_RX_N 256u

static const uint8_t *s_preview;
static uint16_t s_pw;
static uint16_t s_ph;
static volatile uint8_t s_rx[BROW_RX_N];
static volatile uint16_t s_rx_h;
static volatile uint16_t s_rx_t;

#ifdef BROW_TARGET_N6
extern UART_HandleTypeDef huart1;
static uint8_t s_rx_byte;
#endif

void brow_n6_set_preview(const uint8_t *rgb565, uint16_t w, uint16_t h)
{
  s_preview = rgb565;
  s_pw = w;
  s_ph = h;
}

void brow_n6_on_rx_byte(uint8_t byte)
{
  uint16_t next = (uint16_t)((s_rx_h + 1u) % BROW_RX_N);
  if (next == s_rx_t) {
    return;
  }
  s_rx[s_rx_h] = byte;
  s_rx_h = next;
}

static int n6_read_byte(void *user)
{
  uint8_t byte;
  (void)user;
  if (s_rx_t == s_rx_h) {
    return -1;
  }
  byte = s_rx[s_rx_t];
  s_rx_t = (uint16_t)((s_rx_t + 1u) % BROW_RX_N);
  return (int)byte;
}

static int n6_capture(void *user, uint8_t *gray, uint16_t w, uint16_t h)
{
  (void)user;
  if (s_preview == 0 || s_pw == 0 || s_ph == 0) {
    return -1;
  }
  return brow_load_rgb565(s_preview, s_pw, s_ph, gray, w, h);
}

#ifdef BROW_TARGET_N6
/*
 * HAL_UART_Transmit 的长度是 uint16_t。整幅 320x240 不能一次发出去。
 * HAL_UART_Receive 的超时填 0 也不能当非阻塞读，所以接收走中断环形缓冲。
 */
static void n6_write(void *user, const uint8_t *data, size_t n)
{
  (void)user;
  while (n > 0u) {
    uint16_t chunk = (n > 256u) ? 256u : (uint16_t)n;
    if (HAL_UART_Transmit(&huart1, (uint8_t *)data, chunk, 1000) != HAL_OK) {
      break;
    }
    data += chunk;
    n -= chunk;
  }
}

void brow_n6_uart_rx_start(void)
{
  (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1);
}

#ifdef BROW_N6_OWN_UART_CB
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *hu)
{
  if (hu->Instance == USART1) {
    brow_n6_on_rx_byte(s_rx_byte);
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1);
  }
}
#endif
#else
static void n6_write(void *user, const uint8_t *data, size_t n)
{
  (void)user;
  (void)data;
  (void)n;
}
#endif

void brow_n6_bind(brow_port_t *port)
{
  port->user = 0;
  port->read_byte = n6_read_byte;
  port->write = n6_write;
  port->capture = n6_capture;
  port->draw = 0;
}

int brow_n6_ring_selftest(void)
{
  int i;
  s_rx_h = 0;
  s_rx_t = 0;
  if (n6_read_byte(0) != -1) {
    return -1;
  }
  brow_n6_on_rx_byte(0x31);
  if (n6_read_byte(0) != 0x31 || n6_read_byte(0) != -1) {
    return -1;
  }
  for (i = 0; i < 300; i++) {
    brow_n6_on_rx_byte((uint8_t)i);
  }
  for (i = 0; i < 255; i++) {
    if (n6_read_byte(0) != (i & 0xFF)) {
      return -1;
    }
  }
  if (n6_read_byte(0) != -1) {
    return -1;
  }
  for (i = 0; i < 200; i++) {
    brow_n6_on_rx_byte((uint8_t)(100 + (i & 0x7F)));
  }
  for (i = 0; i < 200; i++) {
    int expect = (100 + (i & 0x7F)) & 0xFF;
    if (n6_read_byte(0) != expect) {
      return -1;
    }
  }
  return n6_read_byte(0) == -1 ? 0 : -1;
}
