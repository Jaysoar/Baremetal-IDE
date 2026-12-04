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
#define VMEM_G_X           (24u * 1024u)  // correct answer G_X (lanes 0-15), VLOADed into m24

// Build with -DMXU0_STRESS_INJECT=1 to flip one bit of the correct answer after loading: every
// pass's check must then fail (tests the on-chip check itself).
#ifndef MXU0_STRESS_INJECT
#define MXU0_STRESS_INJECT 0
#endif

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

static unsigned atlas_load(void);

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
// (Penguin has no DRAM), clear the check area and the stop flag, and read both back.
// Returns the number of words that read back wrong.
static unsigned atlas_load(void) {
  unsigned bad = 0;
  for (unsigned i = 0; i < NWORDS(mxu0_stress_program); i++)
    REG32(ATLAS_IMEM_BASE + 4 * i) = mxu0_stress_program[i];
  for (unsigned i = 0; i < NWORDS(mxu0_stress_vmem); i++)
    REG32(ATLAS_VMEM_BASE + 4 * i) = mxu0_stress_vmem[i];
  for (unsigned i = 0; i < CHECK_AREA_WORDS; i++)
    REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_CHECK + 4 * i) = 0;
  REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_FLAG) = 0;
  REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_PROGRESS) = 0;
  REG32(ATLAS_CSR_DBG0) = 0;
  REG32(ATLAS_CSR_DBG1) = 0;
  asm volatile("fence" ::: "memory");
  if (MXU0_STRESS_INJECT) {
    REG32(ATLAS_VMEM_BASE + VMEM_G_X) ^= 1;  // LSB of G_X[0][0]
    asm volatile("fence" ::: "memory");
    return 0;  // readback would (correctly) flag the flipped word
  }
  for (unsigned i = 0; i < NWORDS(mxu0_stress_program); i++)
    bad += REG32(ATLAS_IMEM_BASE + 4 * i) != mxu0_stress_program[i];
  for (unsigned i = 0; i < NWORDS(mxu0_stress_vmem); i++)
    bad += REG32(ATLAS_VMEM_BASE + 4 * i) != mxu0_stress_vmem[i];
  return bad;
}



void app_main() {
  uint64_t start, now, stop_start;
  uint32_t dbg0 = 0;

  printf("mxu0-stress: start pattern=%s seed=%u seconds=%u clock=%uHz pass_cycles=%u status=0x%x%s\n",
         MXU0_STRESS_PATTERN, (unsigned)MXU0_STRESS_SEED, (unsigned)seconds, (unsigned)sys_clk_freq,
         MXU0_STRESS_PASS_CYCLES, (unsigned)REG32(ATLAS_CSR_STATUS),
         MXU0_STRESS_INJECT ? " INJECT (expect a failed check)" : "");

  unsigned bad = atlas_load();
  if (bad) {
    printf("mxu0-stress: %u IMEM/VMEM words read back wrong\n", bad);
    printf("Test failed\n");
    return;
  }

  // Start the program atlas_load() put in IMEM. Wait out `seconds`, stopping early if Atlas
  // reports a failed check.
  REG32(ATLAS_CSR_EXEC) = ATLAS_EXEC_START;
  asm volatile("fence" ::: "memory");
  asm volatile("rdcycle %0" : "=r"(start));
  do {
    dbg0 = REG32(ATLAS_CSR_DBG0);
    asm volatile("rdcycle %0" : "=r"(now));
  } while (!dbg0 && now - start < seconds * sys_clk_freq);

  // Set the stop flag: Atlas pops and checks the last pass (~600 cycles), then writes DBG0.
  // The 0.1 s limit only matters if Atlas has hung.
  REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_FLAG) = 1;
  asm volatile("fence" ::: "memory");
  asm volatile("rdcycle %0" : "=r"(stop_start));
  do {
    dbg0 = REG32(ATLAS_CSR_DBG0);
    asm volatile("rdcycle %0" : "=r"(now));
  } while (!dbg0 && now - stop_start < sys_clk_freq / 10);

  // If Atlas runs at the CPU's clock, passes ~= elapsed cycles / pass length.
  printf("mxu0-stress: dbg0=%u passes=%u progress=%u status=0x%x elapsed=%ums expected_passes~%u\n",
         (unsigned)dbg0, (unsigned)REG32(ATLAS_CSR_DBG1),
         (unsigned)REG32(ATLAS_VMEM_BASE + MXU0_STRESS_VMEM_PROGRESS), (unsigned)REG32(ATLAS_CSR_STATUS),
         (unsigned)((now - start) / (sys_clk_freq / 1000)), (unsigned)((now - start) / MXU0_STRESS_PASS_CYCLES));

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

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1) {
    app_main();
    return 0;
  }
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
