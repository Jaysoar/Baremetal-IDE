/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Shmoo test: Saturn FP8 (e4m3, e5m2) 32x32x32 matmul, repeated
  *                   for a set number of seconds and checked against golden data.
  *                   Adapted from chipyard generators/saturn/benchmarks/vec-mx-matmul
  *                   (saturn de04946). Run with scripts/shmoo/run.sh.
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
#include "rvv_mx.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

#define TEST_DATA(type, name, otype) \
    extern type name ## _a[] __attribute__((aligned(64))); \
    extern type name ## _b[] __attribute__((aligned(64))); \
    extern otype name ## _c[] __attribute__((aligned(64))); \
    extern type name ## _at[] __attribute__((aligned(64))); \
    extern type name ## _bt[] __attribute__((aligned(64))); \
    extern otype name ## _out[] __attribute__((aligned(64)));;

#define TEST_VECTOR_OUTER(name, isew, osew, ealt, ivle, ovse) \
    avl = N; \
    { \
        size_t n = 0; \
        while (n < N) { \
            VSETVLI_ALTFMT(vl, avl, isew, LMUL_M1, ealt); \
            for (size_t m = 0; m < M; m += 8) { \
                VSETVLI_ALTFMT_X0(vl * 16, osew, LMUL_M8, 0); \
                asm volatile("vmv.v.x v16, x0"); \
                asm volatile("vmv.v.x v24, x0"); \
                for (size_t k = 0; k < K; k ++) { \
                    VSETVLI_ALTFMT_X0(vl, isew, LMUL_M1, ealt); \
                    asm volatile(ivle " v0, (%0)" : : "r"(name ## _b + n + (k * N))); \
                    asm volatile("vmv.v.x v8, %0" : : "r"(name ## _a[k + (m + 0) * K])); \
                    asm volatile("vmv.v.x v9, %0" : : "r"(name ## _a[k + (m + 1) * K])); \
                    asm volatile("vmv.v.x v10, %0" : : "r"(name ## _a[k + (m + 2) * K])); \
                    asm volatile("vmv.v.x v11, %0" : : "r"(name ## _a[k + (m + 3) * K])); \
                    asm volatile("vmv.v.x v12, %0" : : "r"(name ## _a[k + (m + 4) * K])); \
                    asm volatile("vmv.v.x v13, %0" : : "r"(name ## _a[k + (m + 5) * K])); \
                    asm volatile("vmv.v.x v14, %0" : : "r"(name ## _a[k + (m + 6) * K])); \
                    asm volatile("vmv.v.x v15, %0" : : "r"(name ## _a[k + (m + 7) * K])); \
                    asm volatile("vfwmacc.vv v16, v8, v0"); \
                    asm volatile("vfwmacc.vv v18, v9, v0"); \
                    asm volatile("vfwmacc.vv v20, v10, v0"); \
                    asm volatile("vfwmacc.vv v22, v11, v0"); \
                    asm volatile("vfwmacc.vv v24, v12, v0"); \
                    asm volatile("vfwmacc.vv v26, v13, v0"); \
                    asm volatile("vfwmacc.vv v28, v14, v0"); \
                    asm volatile("vfwmacc.vv v30, v15, v0"); \
                } \
                VSETVLI_ALTFMT_X0(vl, osew, LMUL_M2, 0); \
                asm volatile(ovse " v16, (%0)" : : "r"(name ## _out + n + ((m + 0) * N))); \
                asm volatile(ovse " v18, (%0)" : : "r"(name ## _out + n + ((m + 1) * N))); \
                asm volatile(ovse " v20, (%0)" : : "r"(name ## _out + n + ((m + 2) * N))); \
                asm volatile(ovse " v22, (%0)" : : "r"(name ## _out + n + ((m + 3) * N))); \
                asm volatile(ovse " v24, (%0)" : : "r"(name ## _out + n + ((m + 4) * N))); \
                asm volatile(ovse " v26, (%0)" : : "r"(name ## _out + n + ((m + 5) * N))); \
                asm volatile(ovse " v28, (%0)" : : "r"(name ## _out + n + ((m + 6) * N))); \
                asm volatile(ovse " v30, (%0)" : : "r"(name ## _out + n + ((m + 7) * N))); \
            } \
            avl -= vl; \
            n += vl; \
        } \
    }

#define CLEAR_OUT(name, osew) \
    memset(name ## _out, 0, M * N * osew);

#define CHECK_TEST(name) \
    for (size_t m = 0; m < M; m ++) { \
        for (size_t n = 0; n < N; n ++) { \
            uint64_t expected = name ## _c[n + (m * N)]; \
            uint64_t result = name ## _out[n + (m * N)]; \
            if (expected != result) { \
                printf("Test failed\n"); \
                printf("m = %d, n = %d, exp = %x, res = %x\n", m, n, expected, result); \
                exit(1); \
            } \
        } \
    }

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

// Matrix sizes and test data, from data.S
extern size_t M;
extern size_t N;
extern size_t K;
TEST_DATA(uint8_t, e4m3, uint16_t)
TEST_DATA(uint8_t, e5m2, uint16_t)

size_t avl;
size_t vl;

// Run time in seconds (0 = one pass), set over JTAG. In .data so crt0 doesn't zero it.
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
}



void app_main() {
  uint64_t start, now;
  asm volatile("rdcycle %0" : "=r"(start));
  do {
    TEST_VECTOR_OUTER(e4m3, SEW_E8, SEW_E16, 0, "vle8.v", "vse16.v")
    TEST_VECTOR_OUTER(e5m2, SEW_E8, SEW_E16, 1, "vle8.v", "vse16.v")

    CHECK_TEST(e4m3)
    CHECK_TEST(e5m2)
    asm volatile("rdcycle %0" : "=r"(now));
  } while (now - start < seconds * sys_clk_freq);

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