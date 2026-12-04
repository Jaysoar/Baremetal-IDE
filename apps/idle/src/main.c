/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Shmoo baseline: leaves Atlas halted and sleeps Shuttle in
  *                   wfi for a set number of seconds, so mhs-script records the
  *                   chip's idle power. Always prints "All tests passed".
  *                   Run with scripts/shmoo/run-idle.sh.
  ******************************************************************************
  * @attention
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "chip_config.h"
#include "rocketcore.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define MSTATUS_MIE        (1u << 3)

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

// Run time in seconds, set over JTAG. In .data so crt0 doesn't zero it.
uint64_t seconds __attribute__((section(".data"))) = 0;
extern uint64_t sys_clk_freq;  // glossy; set over JTAG

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN PUC */


void app_init() {
  UART_InitType uart_cfg;
  uart_cfg.baudrate = 115200;
  uart_cfg.mode = UART_MODE_TX_RX;
  uart_cfg.stopbits = UART_STOPBITS_2;
  uart_init(UART0, &uart_cfg);
  setvbuf(stdout, NULL, _IONBF, 0);  // unbuffered, so a hang still shows how far it got
}



void app_main() {
  // mtime ticks at the SoC clock / 1000 (chip_config.h's MTIME_FREQ).
  uint64_t ticks_per_s = sys_clk_freq / 1000;
  uint64_t target = clint_get_time(CLINT) + seconds * ticks_per_s;

  // Sleep for `seconds`: only the timer interrupt is enabled and global interrupts stay off, so
  // the timer ends wfi without a trap. Atlas stays halted.
  CLEAR_CSR_BITS("mstatus", MSTATUS_MIE);
  clint_set_timer_interrupt_target(CLINT, 0, target);
  SET_CSR_BITS("mie", MIE_MTIE_MSK);
  while (clint_get_time(CLINT) < target)
    asm volatile("wfi");
  CLEAR_CSR_BITS("mie", MIE_MTIE_MSK);
  clint_set_timer_interrupt_target(CLINT, 0, UINT64_MAX);

  printf("All tests passed\n");
}
/* USER CODE END PUC */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(int argc, char **argv) {
  /* MCU Configuration--------------------------------------------------------*/

  /* Configure the system clock */
  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  /* USER CODE BEGIN Init */
  app_init();
  /* USER CODE END Init */

  /* Run once */
  /* USER CODE BEGIN WHILE */
  app_main();
  return 0;
  /* USER CODE END WHILE */
}

/*
 * Main function for secondary harts
 *
 * Multi-threaded programs should provide their own implementation.
 */
void __attribute__((weak, noreturn)) __main(void) {
  while (1) {
   asm volatile ("wfi");
  }
}
