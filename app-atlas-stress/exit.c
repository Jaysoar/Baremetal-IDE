/* _exit for the UART0 console build: when main returns, park the hart in WFI. */
#include "chip_config.h"
#if defined(TERMINAL_DEVICE_UART0)
__attribute__((noreturn)) void _exit(int code) {
  (void)code;
  for (;;) __asm__ volatile("wfi" ::: "memory");
}
#endif
