#ifndef __CHIP_CONFIG_H
#define __CHIP_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

#include "riscv.h"
#include "clint.h"
#include "plic.h"
#include "uart.h"


// ================================
//  System Clock
// ================================
// Default SoC clock in Hz (pbus, which also clocks the UART). It only sets the
// starting value of glossy's sys_clk_freq; scripts/shmoo/run.sh overwrites that
// over JTAG with the real frequency. The chip config assumes 500 MHz.
#define SYS_CLK_FREQ   100000000

// CLINT time base frequency in Hz (pbus / 1000). Only used by sleep()/msleep()/usleep().
#define MTIME_FREQ     100000


// ================================
//  MMIO devices
// ================================
// Addresses from the device tree in the Penguin bootrom
#define DEBUG_CONTROLLER_BASE   0x00000000U
#define BOOT_ADDR_REG_BASE      0x00001000U
#define BOOTROM_BASE            0x00010000U
#define CLOCK_GATER_BASE        0x00100000U
#define TILE_RESET_SETTER_BASE  0x00110000U
#define CLINT_BASE              0x02000000U
#define TRACE_ENCODER_BASE      0x03000000U
#define TRACE_SINK_DMA_BASE     0x03010000U
#define SCRATCH_BASE            0x08000000U
#define PLIC_BASE               0x0C000000U
#define UART_BASE               0x10020000U

/* Peripheral Pointer Definition */
#define UART0_BASE              (UART_BASE)

/* Peripheral Structure Definition */
#define CLINT                   ((CLINT_Type *)CLINT_BASE)
#define PLIC                    ((PLIC_Type *)PLIC_BASE)
#define PLIC_CC                 ((PLIC_ContextControl_Type *)(PLIC_BASE + 0x00200000U))
#define UART0                   ((UART_Type *)UART0_BASE)

// PLIC interrupt numbers
#define UART0_IRQn              1


#ifdef __cplusplus
}
#endif

#endif // __CHIP_CONFIG_H
