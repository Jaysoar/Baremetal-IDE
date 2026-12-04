/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Shmoo test: worst-case-power stress of Atlas MXU0. Two
  *                   interleaved 32x32x192 FP8 matmuls, one matmul every 32
  *                   cycles with a new weight tile pushed for each, checked on
  *                   chip every pass (see gen/gen_mxu0_stress.py), for a set
  *                   number of seconds. Run with scripts/shmoo/run-mxu0-stress.sh.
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
#include "mxu0_stress_gen.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

// Atlas as the CPU sees it
#define ATLAS_IMEM_BASE    0x00020000UL
#define ATLAS_VMEM_BASE    0x20000000UL
#define ATLAS_CSR_BASE     0x00040000UL
#define ATLAS_CSR_STATUS   (ATLAS_CSR_BASE + 0x08)  // bit 0 halted, bits 2:1 halt reason (2 = ECALL)
#define ATLAS_CSR_DBG0     (ATLAS_CSR_BASE + 0x10)  // written by the program: 1 pass, 2 fail
#define ATLAS_CSR_DBG1     (ATLAS_CSR_BASE + 0x14)  // written by the program: passes checked
#define ATLAS_CSR_EXEC     (ATLAS_CSR_BASE + 0x18)
#define ATLAS_EXEC_START   1u

#define CHECK_AREA_WORDS   256u  // 1 KiB of row sums in VMEM
#define MSIP_DATA_WORDS    8u    // 32 B DMAed to CLINT msip: {1, 0, ..., 0}
#define MIP_WAKE           (MIE_MSIE_MSK | MIE_MTIE_MSK)  // same bit positions in mip
#define MSTATUS_MIE        (1u << 3)

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

#define NWORDS(a) (sizeof(a) / sizeof((a)[0]))
#define REG32(addr) (*(volatile uint32_t *)(addr))

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

// Run time in seconds (0 = one pass), set over JTAG. In .data so crt0 doesn't zero it.
uint64_t seconds __attribute__((section(".data"))) = 0;
extern uint64_t sys_clk_freq;  // glossy; set over JTAG

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */

static void atlas_load(void);
static int sleep_until_woken(uint64_t ticks);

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

// Copy the Atlas program into IMEM and the operand tiles and correct answers into VMEM
// (Penguin has no DRAM), and clear the check area and the stop flag.
static void atlas_load(void) {
  for (unsigned i = 0; i < NWORDS(mxu0_stress_program); i++)
    REG32(ATLAS_IMEM_BASE + 4 * i) = mxu0_stress_program[i];
  for (unsigned i = 0; i < NWORDS(mxu0_stress_vmem); i++)
    REG32(ATLAS_VMEM_BASE + 4 * i) = mxu0_stress_vmem[i];
  for (unsigned i = 0; i < CHECK_AREA_WORDS; i++)
    REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_CHECK + 4 * i) = 0;
  REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_FLAG) = 0;
  REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_PROGRESS) = 0;
  for (unsigned i = 0; i < MSIP_DATA_WORDS; i++)
    REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_MSIP + 4 * i) = i == 0;
  REG32(ATLAS_CSR_DBG0) = 0;
  REG32(ATLAS_CSR_DBG1) = 0;
  asm volatile("fence" ::: "memory");
}

// Sleep until Atlas raises msip (returns 1) or `ticks` of mtime pass (returns 0).
static int sleep_until_woken(uint64_t ticks) {
  uint64_t target = clint_get_time(CLINT) + ticks;
  clint_set_timer_interrupt_target(CLINT, 0, target);
  while (1) {
    if (READ_CSR("mip") & MIE_MSIE_MSK)
      return 1;
    if (clint_get_time(CLINT) >= target)
      return 0;
    asm volatile("wfi");
  }
}



void app_main() {
  uint64_t mtime_start, mtime_elapsed;
  uint32_t dbg0 = 0;

  printf("mxu0-stress: start pattern=%s seed=%u seconds=%u clock=%uHz pass_cycles=%u status=0x%x\n",
         MXU0_STRESS_PATTERN, (unsigned)MXU0_STRESS_SEED, (unsigned)seconds, (unsigned)sys_clk_freq,
         MXU0_STRESS_PASS_CYCLES, (unsigned)REG32(ATLAS_CSR_STATUS));

  atlas_load();

  // mtime ticks at the SoC clock / 1000 (chip_config.h's MTIME_FREQ).
  uint64_t ticks_per_s = sys_clk_freq / 1000;
  CLEAR_CSR_BITS("mstatus", MSTATUS_MIE);
  clint_clear_software_interrupt(CLINT, 0);
  SET_CSR_BITS("mie", MIP_WAKE);

  // Start the program atlas_load() put in IMEM, then sleep for `seconds`. Atlas only wakes the
  // CPU early if a check fails.
  REG32(ATLAS_CSR_EXEC) = ATLAS_EXEC_START;
  asm volatile("fence" ::: "memory");
  mtime_start = clint_get_time(CLINT);
  int msip = sleep_until_woken(seconds * ticks_per_s);

  // Unless Atlas already finished, set the stop flag: Atlas pops and checks the last pass
  // (~600 cycles), writes DBG0 and raises msip. The 0.1 s timeout only matters if Atlas has hung.
  int stopped_early = msip;
  if (!msip) {
    REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_FLAG) = 1;
    asm volatile("fence" ::: "memory");
    msip = sleep_until_woken(ticks_per_s / 10);
  }
  mtime_elapsed = clint_get_time(CLINT) - mtime_start;
  dbg0 = REG32(ATLAS_CSR_DBG0);
  CLEAR_CSR_BITS("mie", MIP_WAKE);
  clint_clear_software_interrupt(CLINT, 0);
  clint_set_timer_interrupt_target(CLINT, 0, UINT64_MAX);

  // mtime ticks every 1000 SoC cycles, so passes ~= ticks * 1000 / pass length if Atlas runs at
  // the SoC clock. (rdcycle doesn't count while the core sleeps in wfi.)
  printf("mxu0-stress: dbg0=%u passes=%u progress=%u status=0x%x stopped_early=%d msip=%d elapsed=%ums expected_passes~%u\n",
         (unsigned)dbg0, (unsigned)REG32(ATLAS_CSR_DBG1),
         (unsigned)REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_PROGRESS), (unsigned)REG32(ATLAS_CSR_STATUS),
         stopped_early, msip, (unsigned)(mtime_elapsed * 1000 / ticks_per_s),
         (unsigned)(mtime_elapsed * 1000 / MXU0_STRESS_PASS_CYCLES));

  if (dbg0 == 1 && REG32(ATLAS_CSR_DBG1) > 0) {
    printf("All tests passed\n");
    return;
  }
  if (dbg0 == 2)
    printf("mxu0-stress: a check was nonzero after about %u passes\n", (unsigned)REG32(ATLAS_CSR_DBG1));
  else if (dbg0 == 0)
    printf("mxu0-stress: Atlas did not finish\n");
  printf("Test failed\n");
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

  /* USER CODE BEGIN */
  app_main();
  /* USER CODE END */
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
