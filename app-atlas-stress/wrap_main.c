/* UART0 console setup before main (linked with -Wl,--wrap=main).
 *
 * Reconstructed from the disassembly of __wrap_main in penguin26-stress-v2/atlas-stress.elf; its source was
 * not in the kit. uart_init computes the baud divisor from glossy's sys_clk_freq at run time, which
 * scripts/shmoo/run.sh sets over JTAG to the real clock, so the console stays at 115200 at any frequency.
 * Same settings as app/src/main.c's app_init(). */
#include "chip_config.h"

int __real_main(int argc, char **argv, char **envp);

int __wrap_main(int argc, char **argv, char **envp) {
  UART_InitType uart_cfg;
  uart_cfg.baudrate = 115200;
  uart_cfg.mode = UART_MODE_TX_RX;
  uart_cfg.stopbits = UART_STOPBITS_2;
  uart_init(UART0, &uart_cfg);
  return __real_main(argc, argv, envp);
}
