/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  * BP41
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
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

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
/* USER CODE END Includes */

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* PATCH-ETAP1 PD */
#define NBTN 8
#define NLED 8                      /* UWAGA: to ZASILANIA PRZYCISKOW (wyjscia), nie lampki */
#define LIGHT_ON  GPIO_PIN_SET      /* zasilanie przycisku wlaczone (na stale!) */
#define LIGHT_OFF GPIO_PIN_RESET
#define PUMP_PORT GPIOB             /* stycznik pompy: PB15 -> Q13, wysoki = zalaczony */
#define PUMP_PIN  GPIO_PIN_15
#define PUMP_ON   GPIO_PIN_SET
#define PUMP_OFF  GPIO_PIN_RESET
#define NOFLOW_MS 5000U

#define DOSE_COUNT     4            /* ile przyciskow dozy (bity 0..DOSE_COUNT-1 maski BM) */
#define BTN_START      4            /* maska 0x010 = PA0 */
#define BTN_STOP       7            /* maska 0x080 = PA8 */
#define BTN_READY_MS   500U         /* blysk przycisku ~200 ms + zapas */
#define ALLOW_MANUAL_PUMP 1         /* 's'/'x' z ekranu (tylko etap 1) */
#define MANUAL_MAX_MS  120000UL     /* reczne wlaczenie: auto-wylaczenie po 2 min */
#define ESP_UART       huart2       /* ekran ESP32 = USART2 (PA2/PA3) */

/* pamiec ustawien w flash (ostatnie NV_PAGES stron 64 KB; w pliku .ld: FLASH LENGTH = 62K) */
#define NV_BASE        0x0800F800UL
#define NV_PAGES       2
#define NV_PAGE_SIZE   1024UL
#define NV_MAGIC       0x5AA5
#define NV_VER         1
#define NV_DOSE_MAX    6
#define PPL_DEFAULT_MILLI 12000UL   /* 12,000 imp/l (YF-DN50) - do kalibracji */

typedef struct { GPIO_TypeDef *p; uint16_t n; } Pin_t;

typedef struct __attribute__((packed)) {
  uint16_t magic;                   /* 0  */
  uint8_t  ver;                     /* 2  */
  uint8_t  sel;                     /* 3  wybrana doza */
  uint32_t seq;                     /* 4  numer kolejny zapisu */
  uint16_t dose_dl[NV_DOSE_MAX];    /* 8  dozy w 0,1 l */
  uint32_t ppl_milli;               /* 20 impulsy/litr x1000 */
  uint32_t total_ml;                /* 24 licznik "Razem" w ml */
  uint16_t spare;                   /* 28 (np. tau kompensacji - etap 3) */
  uint16_t crc;                     /* 30 CRC16 z bajtow 0..29 */
} NvRec_t;

_Static_assert(sizeof(NvRec_t) == 32, "NvRec_t musi miec 32 B");
_Static_assert(NV_PAGES >= 2, "NV_PAGES >= 2");
_Static_assert(DOSE_COUNT >= 1 && DOSE_COUNT <= NV_DOSE_MAX, "DOSE_COUNT 1..6");
_Static_assert(BTN_START < NBTN && BTN_STOP < NBTN && BTN_START >= DOSE_COUNT && BTN_STOP >= DOSE_COUNT, "przyciski");

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
static uint8_t pump_on = 0;

/* PATCH-ETAP1 PV */
/* wejscia przyciskow (stan niski = wcisniety), indeks = bit maski BM= */
static const Pin_t btn[NBTN] = {
 {GPIOA,GPIO_PIN_6},{GPIOB,GPIO_PIN_1},{GPIOB,GPIO_PIN_4},{GPIOB,GPIO_PIN_6},
 {GPIOA,GPIO_PIN_0},{GPIOA,GPIO_PIN_4},{GPIOA,GPIO_PIN_10},{GPIOA,GPIO_PIN_8}};
/* ZASILANIA przyciskow - wszystkie wlaczone na stale, NIE MIGAC */
static const Pin_t led[NLED] = {
 {GPIOB,GPIO_PIN_0},{GPIOB,GPIO_PIN_3},{GPIOB,GPIO_PIN_5},{GPIOB,GPIO_PIN_7},
 {GPIOA,GPIO_PIN_1},{GPIOA,GPIO_PIN_5},{GPIOA,GPIO_PIN_7},{GPIOA,GPIO_PIN_9}};
static uint8_t  btn_prev[NBTN], btn_cnt[NBTN];
static volatile uint32_t flow_pulses = 0;
static int8_t   run_idx = -1;
static uint32_t run_target, run_ml, run_last_pulse_tick, run_last_report, run_last_cnt;
static uint32_t boot_t0, ses_ml, manual_t0;
static uint8_t  boot_done, manual_on, nv_enabled;
static NvRec_t  cfg;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */
static void handle_cmd(UART_HandleTypeDef *h, uint8_t c);

/* PATCH-ETAP1 PFP */
static void app_init(void);
static void app_poll(void);
static void run_start(int i);
static void run_stop(int mode);
static void tx_line(const char *s);
static void pump_set(uint8_t on);
static void send_cfg(void);
static int  nv_save(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */



	uint32_t led_tick = 0;
	uint8_t rx2;
	//char tx[96];


  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_TIM3_Init();
  /* USER CODE BEGIN 2 */
  app_init();

    uint8_t hello[] = "Hello z STM32F103\r\n";

    HAL_UART_Transmit(&huart2, hello, sizeof(hello) - 1, 100);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */






    while (1)
    {
      /* USER CODE END WHILE */

      /* USER CODE BEGIN 3 */
      if ((uint32_t)(HAL_GetTick() - led_tick) >= 500U)
      {
        led_tick = HAL_GetTick();
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
      }

      app_poll();

      if (HAL_UART_Receive(&huart2, &rx2, 1, 0) == HAL_OK)
      {
        handle_cmd(&huart2, rx2);
      }
    }
    /* USER CODE END 3 */
  }




/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_Encoder_InitTypeDef sConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 0;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI1;

  //Kotwica MX_TIM3_Init. Przy prawdziwym enkoderze zmień TIM_ENCODERMODE_TI1 na
  //TIM_ENCODERMODE_TI12. Najlepiej zrobić to w CubeMX, bo przy regeneracji
  //kodu ręczna zmiana zniknie.


  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim3, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);

  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : PB0 PB1 PB10 PB11
                           PB12 PB13 PB14 PB15
                           PB5 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_10|GPIO_PIN_11
                          |GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15
                          |GPIO_PIN_5;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* PATCH-ETAP1: stycznik pompy od razu jako wyjscie w stanie WYLACZONYM */
  HAL_GPIO_WritePin(PUMP_PORT, PUMP_PIN, PUMP_OFF);
  GPIO_InitStruct.Pin = PUMP_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(PUMP_PORT, &GPIO_InitStruct);
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* PATCH-ETAP1 FUNCS */

/* ---- linker: symbole GNU do kontroli rozmiaru programu (weak = brak symbolu nie psuje buildu) ---- */
extern uint32_t _sidata __attribute__((weak));
extern uint32_t _sdata  __attribute__((weak));
extern uint32_t _edata  __attribute__((weak));

static void tx_line(const char *s)
{
  HAL_UART_Transmit(&ESP_UART, (uint8_t *)s, (uint16_t)strlen(s), 50);
}

static void pump_set(uint8_t on)
{
  HAL_GPIO_WritePin(PUMP_PORT, PUMP_PIN, on ? PUMP_ON : PUMP_OFF);
  pump_on = on;
}

/* ================= pamiec ustawien we flash (dziennik rekordow, 2 strony) ================= */
#define NV_SLOTS ((int)(NV_PAGE_SIZE / sizeof(NvRec_t)))

static uint16_t crc16(const uint8_t *d, uint32_t n)
{
  uint16_t c = 0xFFFF;
  while (n--) {
    c ^= (uint16_t)((uint16_t)(*d++) << 8);
    for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  }
  return c;
}

static const NvRec_t *nv_slot(int pg, int s)
{
  return (const NvRec_t *)(NV_BASE + (uint32_t)pg * NV_PAGE_SIZE + (uint32_t)s * sizeof(NvRec_t));
}

static int nv_blank(const NvRec_t *r)
{
  const uint16_t *w = (const uint16_t *)r;
  for (unsigned i = 0; i < sizeof(NvRec_t) / 2; i++) if (w[i] != 0xFFFF) return 0;
  return 1;
}

static int nv_valid(const NvRec_t *r)
{
  return r->magic == NV_MAGIC && r->ver == NV_VER &&
         crc16((const uint8_t *)r, sizeof(NvRec_t) - 2) == r->crc;
}

static int nv_page_blank(int pg)
{
  for (int s = 0; s < NV_SLOTS; s++) if (!nv_blank(nv_slot(pg, s))) return 0;
  return 1;
}

static int nv_find_best(int *bpg, int *bsl)
{
  int found = 0; uint32_t bseq = 0;
  for (int pg = 0; pg < NV_PAGES; pg++)
    for (int s = 0; s < NV_SLOTS; s++) {
      const NvRec_t *r = nv_slot(pg, s);
      if (nv_valid(r) && (!found || r->seq > bseq)) { found = 1; bseq = r->seq; *bpg = pg; *bsl = s; }
    }
  return found;
}

static int nv_range_ok(uint32_t a, uint32_t len)
{
  return a >= NV_BASE && (a + len) <= (NV_BASE + (uint32_t)NV_PAGES * NV_PAGE_SIZE);
}

/* program (kod + .data) nie moze wejsc na zarezerwowane strony */
static int nv_image_ok(void)
{
  if (&_sidata == 0 || &_sdata == 0 || &_edata == 0) return 1;  /* brak symboli: nie sprawdzam */
  uint32_t end = (uint32_t)&_sidata + ((uint32_t)&_edata - (uint32_t)&_sdata);
  return end <= NV_BASE;
}

static int nv_erase(int pg)
{
  FLASH_EraseInitTypeDef e;
  uint32_t perr = 0xFFFFFFFFU;
  uint32_t a = NV_BASE + (uint32_t)pg * NV_PAGE_SIZE;
  HAL_StatusTypeDef st;
  if (!nv_range_ok(a, NV_PAGE_SIZE)) return 0;
  memset(&e, 0, sizeof(e));
  e.TypeErase = FLASH_TYPEERASE_PAGES;
  e.PageAddress = a;
  e.NbPages = 1;
  HAL_FLASH_Unlock();
  st = HAL_FLASHEx_Erase(&e, &perr);
  HAL_FLASH_Lock();
  return st == HAL_OK && perr == 0xFFFFFFFFU;
}

static int nv_prog(uint32_t a, const void *src, uint32_t len)
{
  const uint8_t *s = (const uint8_t *)src;
  int ok = 1;
  if (!nv_range_ok(a, len) || (a & 1U) || (len & 1U)) return 0;
  HAL_FLASH_Unlock();
  for (uint32_t i = 0; i < len; i += 2) {
    uint16_t hw = (uint16_t)(s[i] | ((uint16_t)s[i + 1] << 8));
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, a + i, hw) != HAL_OK) { ok = 0; break; }
  }
  HAL_FLASH_Lock();
  return ok && memcmp((const void *)a, src, len) == 0;
}

static void nv_defaults(void)
{
  static const uint16_t d[NV_DOSE_MAX] = {50, 100, 200, 500, 50, 100};  /* 5/10/20/50 l */
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = NV_MAGIC; cfg.ver = NV_VER; cfg.sel = 0;
  for (int i = 0; i < NV_DOSE_MAX; i++) cfg.dose_dl[i] = d[i];
  cfg.ppl_milli = PPL_DEFAULT_MILLI;
}

static void nv_sanitize(void)
{
  for (int i = 0; i < NV_DOSE_MAX; i++)
    if (cfg.dose_dl[i] < 1 || cfg.dose_dl[i] > 9999) cfg.dose_dl[i] = 100;
  if (cfg.ppl_milli < 1000UL || cfg.ppl_milli > 200000UL) cfg.ppl_milli = PPL_DEFAULT_MILLI;
  if (cfg.sel >= DOSE_COUNT) cfg.sel = 0;
}

static void nv_load(void)
{
  int pg = 0, sl = 0;
  nv_enabled = (uint8_t)nv_image_ok();
  nv_defaults();
  if (nv_find_best(&pg, &sl)) { memcpy(&cfg, nv_slot(pg, sl), sizeof(cfg)); nv_sanitize(); }
}

/* zwraca 0 = OK; <0 = blad. Zapis tylko przy wylaczonej pompie. */
static int nv_save(void)
{
  int pg = 0, sl = 0, tp, ts;
  uint32_t seq = 0;
  NvRec_t rec;
  if (!nv_enabled) return -1;
  if (pump_on) return -2;
  if (nv_find_best(&pg, &sl)) {
    seq = nv_slot(pg, sl)->seq;
    tp = pg; ts = sl + 1;
    while (ts < NV_SLOTS && !nv_blank(nv_slot(tp, ts))) ts++;
    if (ts >= NV_SLOTS) {                       /* strona pelna: kolejna, najnowszy rekord zostaje na starej */
      tp = (pg + 1) % NV_PAGES; ts = 0;
      if (!nv_page_blank(tp) && !nv_erase(tp)) return -3;
    }
  } else {
    tp = 0; ts = 0;
    if (!nv_page_blank(0) && !nv_erase(0)) return -3;
  }
  rec = cfg;
  rec.magic = NV_MAGIC; rec.ver = NV_VER; rec.seq = seq + 1U; rec.spare = 0;
  rec.crc = crc16((const uint8_t *)&rec, sizeof(rec) - 2);
  if (!nv_prog((uint32_t)nv_slot(tp, ts), &rec, sizeof(rec))) return -4;
  cfg.seq = rec.seq;
  return 0;
}

static int nv_commit(void)
{
  char t[32];
  int r = nv_save();
  if (r != 0) { snprintf(t, sizeof(t), "ERR=NVWRITE,%d\r\n", r); tx_line(t); }
  return r;
}

/* CFG=<n>;<d0>,<d1>,..;<sel>;<imp/l x1000>;<razem ml>;<nv ok> */
static void send_cfg(void)
{
  char t[112];
  int n = snprintf(t, sizeof(t), "CFG=%d;", DOSE_COUNT);
  for (int i = 0; i < DOSE_COUNT; i++)
    n += snprintf(t + n, sizeof(t) - (size_t)n, "%s%u", i ? "," : "", (unsigned)cfg.dose_dl[i]);
  snprintf(t + n, sizeof(t) - (size_t)n, ";%d;%lu;%lu;%d\r\n",
           (int)cfg.sel, (unsigned long)cfg.ppl_milli, (unsigned long)cfg.total_ml, (int)nv_enabled);
  tx_line(t);
}

/* ================= aplikacja ================= */
static void app_init(void)
{
  GPIO_InitTypeDef g = {0};
  __HAL_RCC_AFIO_CLK_ENABLE();
  __HAL_AFIO_REMAP_SWJ_NOJTAG();           /* zwalnia PB3/PB4, zostaje SWD */

  /* 1) zasilania przyciskow: wszystkie wlaczone od razu i na stale */
  g.Mode = GPIO_MODE_OUTPUT_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW;
  for (int i = 0; i < NLED; i++) {
    HAL_GPIO_WritePin(led[i].p, led[i].n, LIGHT_ON);
    g.Pin = led[i].n; HAL_GPIO_Init(led[i].p, &g);
  }
  boot_t0 = HAL_GetTick(); boot_done = 0;

  /* 2) wejscia przyciskow */
  g.Mode = GPIO_MODE_INPUT; g.Pull = GPIO_PULLUP;
  for (int i = 0; i < NBTN; i++) { g.Pin = btn[i].n; HAL_GPIO_Init(btn[i].p, &g); btn_prev[i] = 1; }

  /* 3) stycznik pompy: wylaczony */
  HAL_GPIO_WritePin(PUMP_PORT, PUMP_PIN, PUMP_OFF);
  g.Mode = GPIO_MODE_OUTPUT_PP; g.Pull = GPIO_NOPULL; g.Pin = PUMP_PIN;
  HAL_GPIO_Init(PUMP_PORT, &g);

  /* 4) przepływomierz PA11 (EXTI) */
  g.Pin = GPIO_PIN_11; g.Mode = GPIO_MODE_IT_FALLING; g.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOA, &g);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* 5) ustawienia z flash */
  nv_load();
}

/* Jesli CubeMX wygeneruje wlasny EXTI15_10_IRQHandler w stm32f1xx_it.c, usun ten ponizej */
void EXTI15_10_IRQHandler(void) { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_11); }
void HAL_GPIO_EXTI_Callback(uint16_t pin) { if (pin == GPIO_PIN_11) flow_pulses++; }

static void run_start(int i)
{
  char t[48];
  if (run_idx >= 0 || i < 0 || i >= DOSE_COUNT) return;
  run_idx = (int8_t)i;
  manual_on = 0;
  flow_pulses = 0; run_last_cnt = 0;
  run_ml = (uint32_t)cfg.dose_dl[i] * 100UL;
  run_target = (uint32_t)((((uint64_t)run_ml * cfg.ppl_milli) + 500000ULL) / 1000000ULL);
  if (run_target == 0) run_target = 1;
  run_last_pulse_tick = run_last_report = HAL_GetTick();
  pump_set(1);
  snprintf(t, sizeof(t), "RUN=%d,%lu\r\n", i, (unsigned long)run_ml);
  tx_line(t);
  tx_line("PUMP=1\r\n");
}

/* mode: 1 = zakonczone, 0 = brak przeplywu, 2 = przerwane przyciskiem STOP */
static void run_stop(int mode)
{
  char t[48];
  uint32_t p = flow_pulses;
  uint32_t ml = (uint32_t)(((uint64_t)p * 1000000ULL) / cfg.ppl_milli);
  int idx = run_idx;
  pump_set(0);
  run_idx = -1;
  ses_ml += ml;
  cfg.total_ml += ml;
  if (mode == 1)      snprintf(t, sizeof(t), "DONE=%d\r\n", idx);
  else if (mode == 0) snprintf(t, sizeof(t), "ERR=NOFLOW\r\n");
  else                snprintf(t, sizeof(t), "STOP=%d\r\n", idx);
  tx_line(t);
  tx_line("PUMP=0\r\n");
  snprintf(t, sizeof(t), "VOL=%lu,%lu\r\n", (unsigned long)ml, (unsigned long)run_ml);
  tx_line(t);
  snprintf(t, sizeof(t), "SES=%lu\r\n", (unsigned long)ses_ml);
  tx_line(t);
  snprintf(t, sizeof(t), "TOT=%lu\r\n", (unsigned long)cfg.total_ml);
  tx_line(t);
  nv_commit();
}

static void btn_event(int i)
{
  char t[24];
  if (i < DOSE_COUNT) {                         /* wybor dozy - tylko gdy nic nie pracuje */
    if (run_idx < 0 && !pump_on) {
      cfg.sel = (uint8_t)i;
      snprintf(t, sizeof(t), "SEL=%d\r\n", i);
      tx_line(t);
    }
  } else if (i == BTN_START) {
    if (run_idx < 0 && !pump_on) run_start((int)cfg.sel);   /* pauza dojdzie w etapie 2 */
  } else if (i == BTN_STOP) {
    if (run_idx >= 0) run_stop(2);
    else if (pump_on) { pump_set(0); manual_on = 0; tx_line("PUMP=0\r\n"); }
  }
}

static void app_poll(void)
{
  static uint32_t t_btn = 0, t_pl = 0, last_pls = 0xFFFFFFFFU;
  static uint16_t last_mask = 0xFFFFU;
  char t[48];
  uint32_t now = HAL_GetTick();

  if (!boot_done && (uint32_t)(now - boot_t0) >= BTN_READY_MS) {
    boot_done = 1;
    tx_line("STATE=READY\r\n");
    send_cfg();
  }

  if (now - t_btn >= 5U) {
    t_btn = now;
    for (int i = 0; i < NBTN; i++) {
      uint8_t s = (uint8_t)HAL_GPIO_ReadPin(btn[i].p, btn[i].n);
      if (s == btn_prev[i]) btn_cnt[i] = 0;
      else if (++btn_cnt[i] >= 4) {
        btn_prev[i] = s; btn_cnt[i] = 0;
        if (s == GPIO_PIN_RESET) {
          snprintf(t, sizeof(t), "BTN=%d\r\n", i); tx_line(t);
          if (boot_done) btn_event(i);          /* w czasie blysku przyciskow ignoruj */
        }
      }
    }
  }

  /* diagnostyka: maska przyciskow i impulsy (jak w wersji testowej) */
  {
    uint16_t m = 0;
    for (int i = 0; i < NBTN; i++) if (btn_prev[i] == GPIO_PIN_RESET) m |= (uint16_t)(1U << i);
    if (m != last_mask) { last_mask = m; snprintf(t, sizeof(t), "BM=%03X\r\n", m); tx_line(t); }
    if (now - t_pl >= 100U) {
      uint32_t p = flow_pulses;
      t_pl = now;
      if (p != last_pls) { last_pls = p; snprintf(t, sizeof(t), "PLS=%lu\r\n", (unsigned long)p); tx_line(t); }
    }
  }

  if (run_idx >= 0) {
    uint32_t p = flow_pulses;
    if (p != run_last_cnt) { run_last_cnt = p; run_last_pulse_tick = now; }
    if (p >= run_target) run_stop(1);
    else if (now - run_last_pulse_tick > NOFLOW_MS) run_stop(0);
    else if (now - run_last_report >= 200U) {
      run_last_report = now;
      snprintf(t, sizeof(t), "FLOW=%lu,%lu\r\n",
               (unsigned long)(((uint64_t)p * 1000000ULL) / cfg.ppl_milli), (unsigned long)run_ml);
      tx_line(t);
    }
  }

  if (manual_on && (now - manual_t0) > MANUAL_MAX_MS) {
    pump_set(0); manual_on = 0; tx_line("PUMP=0\r\n");
  }
}

/* ================= polecenia z UART (ekran) ================= */
static void line_cmd(const char *s)
{
  char t[48];
  if (strcmp(s, "GET") == 0) {
    send_cfg();
  } else if (strncmp(s, "SETD=", 5) == 0) {          /* SETD=<indeks 0..>,<0,1 l> */
    char *e = NULL;
    long i = strtol(s + 5, &e, 10), v = 0;
    if (e && *e == ',') v = strtol(e + 1, &e, 10); else i = -1;
    if (i < 0 || i >= DOSE_COUNT || v < 1 || v > 9999) tx_line("ERR=ARG\r\n");
    else if (run_idx >= 0 || pump_on) tx_line("ERR=BUSY\r\n");
    else { cfg.dose_dl[i] = (uint16_t)v; nv_commit(); send_cfg(); }
  } else if (strncmp(s, "SETK=", 5) == 0) {          /* SETK=<imp/l x1000> */
    long v = strtol(s + 5, NULL, 10);
    if (v < 1000L || v > 200000L) tx_line("ERR=ARG\r\n");
    else if (run_idx >= 0 || pump_on) tx_line("ERR=BUSY\r\n");
    else { cfg.ppl_milli = (uint32_t)v; nv_commit(); send_cfg(); }
  } else if (strcmp(s, "RTOT") == 0) {
    if (run_idx >= 0 || pump_on) tx_line("ERR=BUSY\r\n");
    else { cfg.total_ml = 0; nv_commit(); send_cfg(); }
  } else if (strcmp(s, "RSES") == 0) {
    ses_ml = 0; tx_line("SES=0\r\n");
  } else if (strcmp(s, "NV") == 0) {
    int pg = 0, sl = 0;
    int f = nv_find_best(&pg, &sl);
    snprintf(t, sizeof(t), "NV=%lu,%d,%d,%d\r\n", f ? (unsigned long)nv_slot(pg, sl)->seq : 0UL,
             f ? pg : -1, f ? sl : -1, (int)nv_enabled);
    tx_line(t);
  } else {
    tx_line("ERR=CMD\r\n");
  }
}

static void handle_cmd(UART_HandleTypeDef *h, uint8_t c)
{
  static char lb[40];
  static uint8_t ln = 0;
  static uint32_t lt = 0;
  char tx[64];
  tx[0] = '\0';

  if (ln > 0 && (HAL_GetTick() - lt) > 200U) ln = 0;      /* niedokonczona linia - porzuc */

  /* polecenia liniowe zaczynaja sie WIELKA litera, jednoznakowe sa male */
  if (ln > 0 || (c >= 'A' && c <= 'Z')) {
    if (c == '\r' || c == '\n') { lb[ln] = '\0'; if (ln > 0) line_cmd(lb); ln = 0; }
    else if (ln < sizeof(lb) - 1) { if (ln == 0) lt = HAL_GetTick(); lb[ln++] = (char)c; }
    else ln = 0;
    return;
  }

  switch (c)
  {
  case 'p':
    snprintf(tx, sizeof(tx), "PONG\r\n");
    break;

  case 'z': case 'u': case 'd': case 'e':               /* enkodera nie ma - zgodnosc ze starym ekranem */
    snprintf(tx, sizeof(tx), "ENC=0\r\n");
    break;

  case 's': case 'x': case 'q':
#if ALLOW_MANUAL_PUMP
    if (c == 's' && run_idx < 0 && boot_done) { pump_set(1); manual_on = 1; manual_t0 = HAL_GetTick(); }
    if (c == 'x') { if (run_idx >= 0) run_stop(2); else { pump_set(0); manual_on = 0; } }
#endif
    snprintf(tx, sizeof(tx), "PUMP=%d\r\n", pump_on);
    break;

  case 'c':
    if (run_idx < 0) { flow_pulses = 0; snprintf(tx, sizeof(tx), "PLS=0\r\n"); }
    else snprintf(tx, sizeof(tx), "ERR=BUSY\r\n");
    break;

  case 'i':
    snprintf(tx, sizeof(tx), "DBG A11=%d PLS=%lu A=%04X B=%04X\r\n",
             (int)HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_11), (unsigned long)flow_pulses,
             (unsigned)GPIOA->ODR, (unsigned)GPIOB->ODR);
    break;

  case 'h':
    snprintf(tx, sizeof(tx), "p q s x c i h | GET SETD= SETK= RTOT RSES NV\r\n");
    break;

  case '\r':
  case '\n':
    break;

  default:
    snprintf(tx, sizeof(tx), "ERR 0x%02X\r\n", c);
    break;
  }

  if (tx[0] != '\0')
  {
    HAL_UART_Transmit(h, (uint8_t *)tx, (uint16_t)strlen(tx), 100);
  }
}

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
