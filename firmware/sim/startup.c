#include <stdint.h>

extern uint32_t __bss_start;
extern uint32_t __bss_end;
extern int main(void);

void Reset_Handler(void)
{
  uint32_t *p = &__bss_start;
  uint32_t *end = &__bss_end;
  while (p < end) {
    *p++ = 0u;
  }
  (void)main();
  for (;;) {
  }
}

__attribute__((section(".vectors"), used, aligned(4)))
const uint32_t g_vectors[2] = {
  0x201E0000u,
  (uint32_t)(uintptr_t)Reset_Handler
};
