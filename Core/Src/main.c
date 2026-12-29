/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  * BP477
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
/* RTC_TEST: 1 = test wykrycia DS3231 (dioda PC13), 0 = firmware jak dotad */
#define RTC_TEST 0
#define RTC_BUILD_Y  26
#define RTC_BUILD_MO 12
#define RTC_BUILD_D  10
#define RTC_BUILD_H  19
#define RTC_BUILD_MI 48
#define RTC_BUILD_S  41
#define RTC_BUILD_DOW 4  /* 1=pon .. 7=nie */

/* PATCH-ETAP1 PD */
#define NBTN 8
#define NLED 8                      /* UWAGA: to ZASILANIA PRZYCISKOW (wyjscia), nie lampki */
#define LIGHT_ON  GPIO_PIN_SET      /* zasilanie przycisku wlaczone (na stale!) */
#define LIGHT_OFF GPIO_PIN_RESET
#define PUMP_PORT GPIOB             /* stycznik pompy: PB15 -> Q13, wysoki = zalaczony */
#define PUMP_PIN  GPIO_PIN_15
#define PUMP_ON   GPIO_PIN_SET
#define PUMP_OFF  GPIO_PIN_RESET
#define NOFLOW_START_MS 5000U       /* od startu/wznowienia do pierwszego impulsu */
#define NOFLOW_RUN_MS   2000U       /* przerwa w impulsach w trakcie pracy */
#define SETTLE_QUIET_MS 1000U       /* koniec wybiegu: tyle ms bez impulsu */
#define SETTLE_MAX_MS   4000U       /* twardy limit liczenia wybiegu */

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

/* PATCH-RAPORTY PD: dzienniki raportow we flash (rekord 8 B; .ld: FLASH LENGTH = 50K) */
#define RL_REC_SZ   8UL
#define RL_PAGE_SZ  1024UL
#define RL_SLOTS    128
#define TD_BASE     0x0800C800UL   /* biezacy dzien (2 strony) */
#define TD_PAGES    2
#define DY_BASE     0x0800D000UL   /* dni (8 stron) */
#define DY_PAGES    8
#define MO_BASE     0x0800F000UL   /* miesiace (2 strony) */
#define MO_PAGES    2

typedef struct __attribute__((packed)) {
  uint16_t date;                    /* (rok<<9)|(mies<<5)|dzien, rok = RR od 2000; dla miesiaca dzien = 0 */
  uint32_t ml;
  uint16_t crc;
} RlRec_t;
_Static_assert(sizeof(RlRec_t) == 8, "RlRec_t musi miec 8 B");
typedef struct { uint32_t base; uint8_t pages; } RlReg_t;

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
/* PATCH-ETAP2 PV */
typedef enum { ST_READY = 0, ST_RUN, ST_PAUSE, ST_ALARM } St_t;
static St_t st = ST_READY;
static uint8_t  settling, fin_pending, got_pulse;
static uint32_t settle_t0, last_ml;
static volatile uint32_t ts_ms[8];        /* znaczniki czasu ostatnich impulsow (pomiar l/min) */
static volatile uint8_t  ts_head, ts_n;
static NvRec_t  cfg;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */
#if RTC_TEST
static void rtc_test_step(void);
#endif
static void rtc_app_step(void);
static int  rtc_set_dt(int yy, int mo, int dd, int hh, int mi);   /* PATCH-ZEGAR */
static void handle_cmd(UART_HandleTypeDef *h, uint8_t c);

/* PATCH-ETAP1 PFP */
static void app_init(void);
static void app_poll(void);
static void run_start(int i);
static void end_run(int mode);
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
#if RTC_TEST
      (void)led_tick;
      rtc_test_step();
#else
      if ((uint32_t)(HAL_GetTick() - led_tick) >= 500U)
      {
        led_tick = HAL_GetTick();
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
      }
#endif

      rtc_app_step();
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
  return end <= TD_BASE;   /* PATCH-RAPORTY */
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
    if (cfg.dose_dl[i] < 1 || cfg.dose_dl[i] > 65535) cfg.dose_dl[i] = 100;
  if (cfg.ppl_milli < 1000UL || cfg.ppl_milli > 1000000000UL) cfg.ppl_milli = PPL_DEFAULT_MILLI;
  if (cfg.sel >= DOSE_COUNT) cfg.sel = 0;
  if ((cfg.spare & 0x3FFFU) > 16383U) cfg.spare = (uint16_t)(cfg.spare & 0xC000U);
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

static void send_cmp(void)
{
  char t[40];
  snprintf(t, sizeof(t), "CMP=%lu,%d,%d\r\n",
           (unsigned long)(cfg.spare & 0x3FFFU),
           (int)((cfg.spare & 0x8000U) ? 1 : 0),
           (int)((cfg.spare & 0x4000U) ? 1 : 0));
  tx_line(t);
}

/* ================= PATCH-RAPORTY: dziennik dzienny i miesieczny we flash ================= */
static const RlReg_t RL_TD = { TD_BASE, TD_PAGES };
static const RlReg_t RL_DY = { DY_BASE, DY_PAGES };
static const RlReg_t RL_MO = { MO_BASE, MO_PAGES };
static uint16_t rep_cur_date;                 /* 0 = brak waznej daty z RTC */
static uint16_t rep_today_date;
static uint32_t rep_today_ml, rep_undated_ml;
static int busy(void);

#define RD_Y(d) ((int)((d) >> 9))
#define RD_M(d) ((int)(((d) >> 5) & 15))
#define RD_D(d) ((int)((d) & 31))

static uint16_t rd_make(int y, int m, int d) { return (uint16_t)((y << 9) | (m << 5) | d); }

static int rd_mdays(int y, int m)
{
  static const uint8_t md[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  return md[m - 1] + ((m == 2 && (y % 4) == 0) ? 1 : 0);
}

static int32_t rd_dn(int y, int m, int d)     /* dni od 2000-01-01 */
{
  static const uint16_t cum[12] = {0,31,59,90,120,151,181,212,243,273,304,334};
  return (int32_t)y * 365 + (y + 3) / 4 + cum[m - 1] + (d - 1) + ((m > 2 && (y % 4) == 0) ? 1 : 0);
}

static uint16_t rd_from_dn(int32_t n)
{
  int y = 0, m = 1;
  if (n < 0) return 0;
  while (y < 99) { int len = 365 + (((y % 4) == 0) ? 1 : 0); if (n < len) break; n -= len; y++; }
  while (m < 12) { int dl = rd_mdays(y, m); if (n < dl) break; n -= dl; m++; }
  return rd_make(y, m, (int)n + 1);
}

static const RlRec_t *rl_slot(const RlReg_t *g, int pg, int s)
{
  return (const RlRec_t *)(g->base + (uint32_t)pg * RL_PAGE_SZ + (uint32_t)s * RL_REC_SZ);
}

static int rl_blank(const RlRec_t *r)
{
  const uint16_t *w = (const uint16_t *)r;
  return w[0] == 0xFFFF && w[1] == 0xFFFF && w[2] == 0xFFFF && w[3] == 0xFFFF;
}

static int rl_valid(const RlRec_t *r)
{
  return r->date != 0 && r->date != 0xFFFF && crc16((const uint8_t *)r, 6) == r->crc;
}

static int rl_newer(const RlRec_t *a, const RlRec_t *b)
{
  return a->date > b->date || (a->date == b->date && a->ml > b->ml);
}

static int rl_page_blank(const RlReg_t *g, int pg)
{
  for (int s = 0; s < RL_SLOTS; s++) if (!rl_blank(rl_slot(g, pg, s))) return 0;
  return 1;
}

static int rl_in(uint32_t a, uint32_t len)
{
  return a >= TD_BASE && (a + len) <= (MO_BASE + (uint32_t)MO_PAGES * RL_PAGE_SZ);
}

static int rl_erase(uint32_t a)
{
  FLASH_EraseInitTypeDef e;
  uint32_t perr = 0xFFFFFFFFU;
  HAL_StatusTypeDef rs;
  if (!rl_in(a, RL_PAGE_SZ)) return 0;
  memset(&e, 0, sizeof(e));
  e.TypeErase = FLASH_TYPEERASE_PAGES;
  e.PageAddress = a;
  e.NbPages = 1;
  HAL_FLASH_Unlock();
  rs = HAL_FLASHEx_Erase(&e, &perr);
  HAL_FLASH_Lock();
  return rs == HAL_OK && perr == 0xFFFFFFFFU;
}

static int rl_prog(uint32_t a, const void *src, uint32_t len)
{
  const uint8_t *s = (const uint8_t *)src;
  int ok = 1;
  if (!rl_in(a, len) || (a & 1U) || (len & 1U)) return 0;
  HAL_FLASH_Unlock();
  for (uint32_t i = 0; i < len; i += 2) {
    uint16_t hw = (uint16_t)(s[i] | ((uint16_t)s[i + 1] << 8));
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, a + i, hw) != HAL_OK) { ok = 0; break; }
  }
  HAL_FLASH_Lock();
  return ok && memcmp((const void *)a, src, len) == 0;
}

static int rl_newest(const RlReg_t *g, int *bp, int *bs)
{
  int f = 0;
  const RlRec_t *b = 0;
  for (int pg = 0; pg < g->pages; pg++)
    for (int s = 0; s < RL_SLOTS; s++) {
      const RlRec_t *r = rl_slot(g, pg, s);
      if (rl_valid(r) && (!f || rl_newer(r, b))) { f = 1; b = r; *bp = pg; *bs = s; }
    }
  return f;
}

/* 0 = OK, <0 = blad. Zapis tylko przy wylaczonej pompie i sprawnej pamieci. */
static int rl_append(const RlReg_t *g, uint16_t date, uint32_t ml)
{
  int pg = 0, sl = 0, tp, ts;
  RlRec_t rec;
  if (!nv_enabled) return -1;
  if (pump_on) return -2;
  if (rl_newest(g, &pg, &sl)) {
    tp = pg; ts = sl + 1;
    while (ts < RL_SLOTS && !rl_blank(rl_slot(g, tp, ts))) ts++;
    if (ts >= RL_SLOTS) {
      tp = (pg + 1) % g->pages; ts = 0;
      if (!rl_page_blank(g, tp) && !rl_erase(g->base + (uint32_t)tp * RL_PAGE_SZ)) return -3;
    }
  } else {
    tp = 0; ts = 0;
    if (!rl_page_blank(g, 0) && !rl_erase(g->base)) return -3;
  }
  rec.date = date; rec.ml = ml;
  rec.crc = crc16((const uint8_t *)&rec, 6);
  if (!rl_prog((uint32_t)rl_slot(g, tp, ts), &rec, sizeof(rec))) return -4;
  return 0;
}

static int rep_dy_has(uint16_t date)
{
  for (int pg = 0; pg < DY_PAGES; pg++)
    for (int s = 0; s < RL_SLOTS; s++) {
      const RlRec_t *r = rl_slot(&RL_DY, pg, s);
      if (r->date == date && rl_valid(r)) return 1;
    }
  return 0;
}

static uint32_t rep_day_ml(uint16_t date)
{
  if (date == 0) return 0;
  if (date == rep_today_date) return rep_today_ml;
  for (int pg = 0; pg < DY_PAGES; pg++)
    for (int s = 0; s < RL_SLOTS; s++) {
      const RlRec_t *r = rl_slot(&RL_DY, pg, s);
      if (r->date == date && rl_valid(r)) return r->ml;
    }
  return 0;
}

static uint32_t rep_month_days(int y, int m)
{
  uint32_t sum = 0;
  for (int pg = 0; pg < DY_PAGES; pg++)
    for (int s = 0; s < RL_SLOTS; s++) {
      const RlRec_t *r = rl_slot(&RL_DY, pg, s);
      if (r->date != 0xFFFF && RD_Y(r->date) == y && RD_M(r->date) == m && rl_valid(r)) sum += r->ml;
    }
  if (rep_today_date && RD_Y(rep_today_date) == y && RD_M(rep_today_date) == m && !rep_dy_has(rep_today_date))
    sum += rep_today_ml;
  return sum;
}

static int rep_mo_get(uint16_t key, uint32_t *ml)
{
  for (int pg = 0; pg < MO_PAGES; pg++)
    for (int s = 0; s < RL_SLOTS; s++) {
      const RlRec_t *r = rl_slot(&RL_MO, pg, s);
      if (r->date == key && rl_valid(r)) { *ml = r->ml; return 1; }
    }
  return 0;
}

static uint32_t rep_month_ml(int y, int m)
{
  uint32_t v;
  if (rep_cur_date && RD_Y(rep_cur_date) == y && RD_M(rep_cur_date) == m) return rep_month_days(y, m);
  if (rep_mo_get(rd_make(y, m, 0), &v)) return v;
  return rep_month_days(y, m);
}

static void rep_close_month(uint16_t od)
{
  uint32_t v, sum;
  uint16_t key = rd_make(RD_Y(od), RD_M(od), 0);
  if (rep_mo_get(key, &v)) return;
  sum = rep_month_days(RD_Y(od), RD_M(od));
  if (sum) rl_append(&RL_MO, key, sum);
}

/* zmiana dnia: zamknij poprzedni dzien (i miesiac) w dzienniku; dni bez pompowania nie zajmuja miejsca */
static void rep_roll(void)
{
  uint16_t od;
  if (!rep_cur_date || busy()) return;
  if (rep_today_date == 0) { rep_today_date = rep_cur_date; rep_today_ml = 0; return; }
  if (rep_cur_date <= rep_today_date) return;
  od = rep_today_date;
  if (rep_today_ml && !rep_dy_has(od) && rl_append(&RL_DY, od, rep_today_ml) != 0) return;   /* ponowi pozniej */
  if (RD_M(od) != RD_M(rep_cur_date) || RD_Y(od) != RD_Y(rep_cur_date)) rep_close_month(od);
  rep_today_date = rep_cur_date;
  rep_today_ml = 0;
}

static void rep_add(uint32_t ml)
{
  if (!rep_cur_date) { rep_undated_ml += ml; return; }
  rep_roll();
  if (rep_today_date == 0) rep_today_date = rep_cur_date;
  rep_today_ml += ml;
  rl_append(&RL_TD, rep_today_date, rep_today_ml);
}

static void rep_init(void)
{
  int pg = 0, sl = 0;
  rep_today_date = 0; rep_today_ml = 0; rep_undated_ml = 0;
  if (rl_newest(&RL_TD, &pg, &sl)) {
    const RlRec_t *r = rl_slot(&RL_TD, pg, sl);
    rep_today_date = r->date; rep_today_ml = r->ml;
  }
}

static void rep_clear(void)
{
  if (busy() || pump_on) { tx_line("ERR=BUSY\r\n"); return; }
  if (!nv_enabled) { tx_line("ERR=NVWRITE,-1\r\n"); return; }
  for (int i = 0; i < TD_PAGES; i++) rl_erase(TD_BASE + (uint32_t)i * RL_PAGE_SZ);
  for (int i = 0; i < DY_PAGES; i++) rl_erase(DY_BASE + (uint32_t)i * RL_PAGE_SZ);
  for (int i = 0; i < MO_PAGES; i++) rl_erase(MO_BASE + (uint32_t)i * RL_PAGE_SZ);
  rep_today_date = 0; rep_today_ml = 0; rep_undated_ml = 0;
  tx_line("RPC=1\r\n");
}

static void rep_line(char t, uint16_t date, uint32_t ml)
{
  char b[48];
  if (t == 'M') snprintf(b, sizeof(b), "RPL=M,20%02d-%02d,%lu\r\n", RD_Y(date), RD_M(date), (unsigned long)ml);
  else          snprintf(b, sizeof(b), "RPL=%c,20%02d-%02d-%02d,%lu\r\n", t, RD_Y(date), RD_M(date), RD_D(date), (unsigned long)ml);
  tx_line(b);
  HAL_Delay(4);                                  /* ekran ma maly bufor odbiorczy */
}

/* REP=D (31 dni) / REP=W (12 tygodni, od poniedzialku) / REP=M (12 miesiecy) */
static void rep_send(char t)
{
  char b[40];
  int cy, cm, cd;
  int32_t dn;
  if (t != 'D' && t != 'W' && t != 'M') { tx_line("ERR=ARG\r\n"); return; }
  if (busy()) { tx_line("ERR=BUSY\r\n"); return; }
  if (!rep_cur_date) { tx_line("RPN\r\n"); return; }
  rep_roll();
  cy = RD_Y(rep_cur_date); cm = RD_M(rep_cur_date); cd = RD_D(rep_cur_date);
  dn = rd_dn(cy, cm, cd);
  snprintf(b, sizeof(b), "RPH=%c,%lu\r\n", t, (unsigned long)rep_undated_ml);
  tx_line(b);
  HAL_Delay(4);
  if (t == 'D') {
    for (int i = 0; i < 31 && dn - i >= 0; i++) {
      uint16_t d = rd_from_dn(dn - i);
      rep_line('D', d, rep_day_ml(d));
    }
  } else if (t == 'W') {
    int32_t ws = dn - ((dn + 5) % 7);            /* poniedzialek biezacego tygodnia */
    for (int i = 0; i < 12 && ws - 7 * i >= 0; i++) {
      int32_t s = ws - 7 * i;
      uint32_t sum = 0;
      for (int k = 0; k < 7 && s + k <= dn; k++) sum += rep_day_ml(rd_from_dn(s + k));
      rep_line('W', rd_from_dn(s), sum);
    }
  } else {
    int base = cy * 12 + (cm - 1);
    for (int i = 0; i < 12 && base - i >= 0; i++) {
      int mm = base - i;
      rep_line('M', rd_make(mm / 12, mm % 12 + 1, 0), rep_month_ml(mm / 12, mm % 12 + 1));
    }
  }
  snprintf(b, sizeof(b), "RPE=%c\r\n", t);
  tx_line(b);
  (void)cd;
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
  rep_init();   /* PATCH-RAPORTY */
}

/* Jesli CubeMX wygeneruje wlasny EXTI15_10_IRQHandler w stm32f1xx_it.c, usun ten ponizej */
void EXTI15_10_IRQHandler(void) { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_11); }
void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
  if (pin == GPIO_PIN_11) {
    flow_pulses++;
    ts_head = (uint8_t)((ts_head + 1U) & 7U);
    ts_ms[ts_head] = HAL_GetTick();
    if (ts_n < 8U) ts_n++;
  }
}

/* PATCH-ETAP6B */
/* PATCH-ETAP5B */
/* PATCH-ETAP2 FUNCS */
static uint32_t cur_ml(void)
{
  return (uint32_t)(((uint64_t)flow_pulses * 1000000ULL) / cfg.ppl_milli);
}

static int busy(void)
{
  return st == ST_RUN || st == ST_PAUSE || settling || pump_on;
}

static volatile uint32_t dbg_rxb, dbg_rxl, dbg_ore;
static volatile uint8_t dbg_last[16];
static volatile uint8_t dbg_li;

static void send_state(void)
{
  static const char *const nm[4] = {"READY", "RUN", "PAUSE", "ALARM"};
  char t[24];
  snprintf(t, sizeof(t), "STATE=%s\r\n", nm[(int)st & 3]);
  tx_line(t);
  if (__HAL_UART_GET_FLAG(&huart2, UART_FLAG_ORE)) { dbg_ore++; __HAL_UART_CLEAR_OREFLAG(&huart2); }
  { char u[40]; snprintf(u, sizeof(u), "RXD=%lu,%lu,%lu\r\n", (unsigned long)dbg_rxb, (unsigned long)dbg_rxl, (unsigned long)dbg_ore); tx_line(u); }
  {
    char a[20], h[20], o[40]; uint8_t k;
    for (k = 0; k < 16; k++) { uint8_t b = dbg_last[(uint8_t)(dbg_li + k) & 15U]; a[k] = (b >= 32 && b < 127) ? (char)b : '.'; }
    a[16] = 0;
    for (k = 0; k < 8; k++) snprintf(h + 2 * k, 3, "%02X", dbg_last[(uint8_t)(dbg_li - 8 + k) & 15U]);
    snprintf(o, sizeof(o), "RXA=%s\r\n", a); tx_line(o);
    snprintf(o, sizeof(o), "RXH=%s\r\n", h); tx_line(o);
  }
  snprintf(t, sizeof(t), "ACT=%d\r\n", (st == ST_RUN || st == ST_PAUSE) ? (int)run_idx : -1);
  tx_line(t);
}

/* VOL=<przepompowane ml>,<cel ml> */
static void send_vol(void)
{
  char t[40];
  uint32_t ml = (st == ST_RUN || st == ST_PAUSE || settling || fin_pending) ? cur_ml() : last_ml;
  snprintf(t, sizeof(t), "VOL=%lu,%lu\r\n", (unsigned long)ml, (unsigned long)run_ml);
  tx_line(t);
}

/* przeplyw w 0,1 l/min z okresu ostatnich impulsow (do 8 impulsow / 2 s) */
static uint32_t calc_rate_x10(void)
{
  uint32_t t[8], newest, oldest, dt, now;
  uint8_t h, n, i, cnt;
  __disable_irq();
  h = ts_head; n = ts_n;
  for (i = 0; i < 8; i++) t[i] = ts_ms[i];
  __enable_irq();
  now = HAL_GetTick();
  if (n < 2U) return 0;
  newest = t[h];
  if ((uint32_t)(now - newest) > 1500U) return 0;
  oldest = newest; cnt = 1;
  for (i = 1; i < n; i++) {
    uint32_t v = t[(uint8_t)(h - i) & 7U];
    if ((uint32_t)(newest - v) > 2000U) break;
    oldest = v; cnt++;
  }
  dt = newest - oldest;
  if (cnt < 2U || dt == 0U) return 0;
  return (uint32_t)((600000000ULL * (uint64_t)(cnt - 1U)) / ((uint64_t)dt * cfg.ppl_milli));
}

static void begin_settle(void)
{
  settling = 1;
  settle_t0 = HAL_GetTick();
}

/* rozliczenie dozy po ustaniu wybiegu: Sesja, Razem, zapis do flash */
static void finalize_run(void)
{
  char t[40];
  uint32_t ml = cur_ml();
  last_ml = ml;
  ses_ml += ml;
  cfg.total_ml += ml;
  if (run_idx >= 0 && (cfg.spare & 0xC000U) == 0xC000U) {
    uint32_t over = (ml > run_ml) ? (ml - run_ml) : 0;
    uint32_t avg = cfg.spare & 0x7FFFU;
    avg = (avg == 0) ? over : (uint32_t)(((uint64_t)avg * 3 + over) / 4);
    if (avg > 32767U) avg = 32767U;
    cfg.spare = (uint16_t)(0x8000U | avg);
  }
  fin_pending = 0;
  send_vol();
  snprintf(t, sizeof(t), "SES=%lu\r\n", (unsigned long)ses_ml);
  tx_line(t);
  snprintf(t, sizeof(t), "TOT=%lu\r\n", (unsigned long)cfg.total_ml);
  tx_line(t);
  nv_commit();
  if (ml) rep_add(ml);   /* PATCH-RAPORTY */
  send_cmp();
}

static void select_dose(int i)
{
  char t[16];
  cfg.sel = (uint8_t)i;
  run_ml = (uint32_t)cfg.dose_dl[i] * 100UL;
  last_ml = 0;
  snprintf(t, sizeof(t), "SEL=%d\r\n", i);
  tx_line(t);
  send_vol();
}

static void run_start(int i)
{
  char t[48];
  if (st != ST_READY || settling || pump_on || i < -1 || i >= DOSE_COUNT) return;
  run_idx = (int8_t)i;
  manual_on = 0;
  flow_pulses = 0; run_last_cnt = 0; got_pulse = 0; fin_pending = 0; last_ml = 0;
  run_ml = (i >= 0) ? ((uint32_t)cfg.dose_dl[i] * 100UL) : 0UL;
  run_target = (uint32_t)((((uint64_t)run_ml * cfg.ppl_milli) + 500000ULL) / 1000000ULL);
  if (run_target == 0) run_target = 1;
  if (cfg.spare & 0x8000U) {
    uint32_t over = cfg.spare & 0x3FFFU;
    uint32_t cut = (uint32_t)(((uint64_t)over * cfg.ppl_milli) / 1000000ULL);
    if (cut >= run_target) run_target = 1;
    else run_target -= cut;
  }
  if (i < 0) run_target = 0xFFFFFFFFUL;   /* START bez dozy: do STOP */
  run_last_pulse_tick = run_last_report = HAL_GetTick();
  st = ST_RUN;
  pump_set(1);
  snprintf(t, sizeof(t), "RUN=%d,%lu\r\n", i, (unsigned long)run_ml);
  tx_line(t);
  tx_line("PUMP=1\r\n");
  send_state();
}

static void run_pause(void)
{
  pump_set(0);
  st = ST_PAUSE;
  begin_settle();
  tx_line("PUMP=0\r\n");
  send_state();
  send_vol();
}

static void run_resume(void)
{
  settling = 0;
  got_pulse = 0;
  run_last_cnt = flow_pulses;
  run_last_pulse_tick = run_last_report = HAL_GetTick();
  st = ST_RUN;
  pump_set(1);
  tx_line("PUMP=1\r\n");
  send_state();
}

/* mode: 1 = zakonczone, 0 = brak przeplywu (ALARM), 2 = STOP */
static void end_run(int mode)
{
  char t[32];
  int idx = run_idx;
  if (pump_on) pump_set(0);
  fin_pending = 1;
  st = (mode == 0) ? ST_ALARM : ST_READY;
  if (!settling) begin_settle();
  if (mode == 1)      snprintf(t, sizeof(t), "DONE=%d\r\n", idx);
  else if (mode == 0) snprintf(t, sizeof(t), "ERR=NOFLOW\r\n");
  else                snprintf(t, sizeof(t), "STOP=%d\r\n", idx);
  tx_line(t);
  if (mode == 0) tx_line("ALARM=NOFLOW\r\n");
  tx_line("PUMP=0\r\n");
  send_state();
}

static void btn_event(int i)
{
  if (i < DOSE_COUNT) {                         /* wybor dozy - tylko w stanie GOTOWA */
    if (st == ST_READY && !busy()) run_start(i);
  } else if (i == BTN_START) {
    if (st == ST_READY && !busy()) run_start(-1);
  } else if (i == BTN_STOP) {
    if (st == ST_RUN || st == ST_PAUSE) end_run(2);
    else if (st == ST_ALARM) { st = ST_READY; send_state(); send_vol(); }
    else if (pump_on) { pump_set(0); manual_on = 0; tx_line("PUMP=0\r\n"); }
  }
}

static void app_poll(void)
{
  static uint32_t t_btn = 0, t_pl = 0, t_rep = 0, last_pls = 0xFFFFFFFFU;
  static uint16_t last_mask = 0xFFFFU;
  char t[48];
  uint32_t now = HAL_GetTick();

  if (!boot_done && (uint32_t)(now - boot_t0) >= BTN_READY_MS) {
    boot_done = 1;
    run_ml = (uint32_t)cfg.dose_dl[cfg.sel] * 100UL;
    send_state();
    send_cfg();
    send_vol();
    send_cmp();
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

  /* diagnostyka: maska przyciskow i impulsy */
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

  if (st == ST_RUN) {
    uint32_t p = flow_pulses;
    if (p != run_last_cnt) { run_last_cnt = p; run_last_pulse_tick = now; got_pulse = 1; }
    if (p >= run_target) end_run(1);
    else if ((uint32_t)(now - run_last_pulse_tick) > (got_pulse ? NOFLOW_RUN_MS : NOFLOW_START_MS)) end_run(0);
    else if ((uint32_t)(now - run_last_report) >= 200U) {
      run_last_report = now;
      snprintf(t, sizeof(t), "FLOW=%lu,%lu\r\n",
               (unsigned long)(((uint64_t)p * 1000000ULL) / cfg.ppl_milli), (unsigned long)run_ml);
      tx_line(t);
      send_vol();

      snprintf(t, sizeof(t), "SES=%lu\r\n", (unsigned long)(ses_ml + cur_ml()));
      tx_line(t);

      snprintf(t, sizeof(t), "RATE=%lu\r\n", (unsigned long)calc_rate_x10());
      tx_line(t);
    }
  }

  if (settling) {                                /* liczenie impulsow z wybiegu pompy */
    uint32_t lastp = ts_n ? ts_ms[ts_head] : 0U;
    uint32_t ref = ((int32_t)(lastp - settle_t0) > 0) ? lastp : settle_t0;
    if ((uint32_t)(now - ref) >= SETTLE_QUIET_MS || (uint32_t)(now - settle_t0) >= SETTLE_MAX_MS) {
      settling = 0;
      if (fin_pending) finalize_run();
    }
  }

  if (boot_done && (uint32_t)(now - t_rep) >= 1000U) {   /* cykliczna synchronizacja ekranu */
    t_rep = now;
    send_state();
    if (st != ST_RUN) {
      send_cfg();
      send_vol();
      snprintf(t, sizeof(t), "RATE=%lu\r\n", (unsigned long)calc_rate_x10());
      tx_line(t);
    }
  }

  { static uint32_t t_roll = 0;                 /* PATCH-RAPORTY: zmiana dnia */
    if (boot_done && (uint32_t)(now - t_roll) >= 10000U) { t_roll = now; rep_roll(); } }

  if (manual_on && (uint32_t)(now - manual_t0) > MANUAL_MAX_MS) {
    pump_set(0); manual_on = 0; tx_line("PUMP=0\r\n");
  }
}

/* ================= polecenia z UART (ekran) ================= */
static void line_cmd(const char *s)
{
  char t[48];
  dbg_rxl++;
  if (strncmp(s, "SETD", 4) == 0) { snprintf(t, sizeof(t), "RX=%.40s\r\n", s); tx_line(t); }
  if (strcmp(s, "GET") == 0) {
    send_cfg();
    send_state();
    send_vol();
    send_cmp();
  } else if (strncmp(s, "SETD=", 5) == 0) {          /* SETD=<indeks 0..>,<0,1 l> */
    char *e = NULL;
    long i = strtol(s + 5, &e, 10), v = 0;
    if (e && *e == ',') v = strtol(e + 1, &e, 10); else i = -1;
    if (i < 0 || i >= DOSE_COUNT || v < 1 || v > 65535) tx_line("ERR=ARG\r\n");
    else if (busy()) tx_line("ERR=BUSY\r\n");
    else {
      cfg.dose_dl[i] = (uint16_t)v;
      if (st == ST_READY && i == (long)cfg.sel) { run_ml = (uint32_t)v * 100UL; last_ml = 0; }
      int r = nv_commit(); send_cfg(); send_vol();
      snprintf(t, sizeof(t), "ACK=SETD,%ld,%ld,%d,%u\r\n", i, v, r, (unsigned)cfg.dose_dl[i]); tx_line(t);
    }
  } else if (strncmp(s, "SETK=", 5) == 0) {          /* SETK=<imp/l x1000> */
    long v = strtol(s + 5, NULL, 10);
    if (v < 1000L || v > 1000000000L) tx_line("ERR=ARG\r\n");
    else if (busy()) tx_line("ERR=BUSY\r\n");
    else { cfg.ppl_milli = (uint32_t)v; nv_commit(); send_cfg(); }
  } else if (strcmp(s, "RTOT") == 0) {
    if (busy()) tx_line("ERR=BUSY\r\n");
    else { cfg.total_ml = 0; nv_commit(); send_cfg(); }
  } else if (strcmp(s, "RSES") == 0) {
    ses_ml = 0; tx_line("SES=0\r\n");
  } else if (strncmp(s, "SEL=", 4) == 0) {
    long i = strtol(s + 4, NULL, 10);
    if (i < 0 || i >= DOSE_COUNT) tx_line("ERR=ARG\r\n");
    else if (busy()) tx_line("ERR=BUSY\r\n");
    else select_dose((int)i);
  } else if (strncmp(s, "DOSE=", 5) == 0) {
    long i = strtol(s + 5, NULL, 10);
    if (i < 0 || i >= DOSE_COUNT) tx_line("ERR=ARG\r\n");
    else if (st == ST_READY && !busy()) run_start((int)i);
  } else if (strcmp(s, "START") == 0) {
    if (st == ST_READY && !busy()) run_start(-1);
  } else if (strcmp(s, "STOP") == 0) {
    if (st == ST_RUN || st == ST_PAUSE) end_run(2);
    else if (st == ST_ALARM) { st = ST_READY; send_state(); send_vol(); }
  } else if (strncmp(s, "CMPEN=", 6) == 0) {
    int on = atoi(s + 6);
    if (on) cfg.spare |= 0x8000U; else cfg.spare &= (uint16_t)~0x8000U;
    nv_commit(); send_cmp();
  } else if (strcmp(s, "CMP0") == 0) {
    cfg.spare = (uint16_t)(cfg.spare & 0x8000U);
    nv_commit(); send_cmp();
  } else if (strncmp(s, "SETCMP=", 7) == 0) {
    long v = strtol(s + 7, NULL, 10);
    if (v < 0 || v > 16383) tx_line("ERR=ARG\r\n");
    else if (busy()) tx_line("ERR=BUSY\r\n");
    else {
      cfg.spare = (uint16_t)((cfg.spare & 0xC000U) | (uint16_t)v);
      cfg.spare = (uint16_t)(cfg.spare & ~0x4000U);   /* recznie */
      nv_commit(); send_cmp();
    }
  } else if (strncmp(s, "CMPAUTO=", 8) == 0) {
    int on = atoi(s + 8);
    if (on) cfg.spare |= 0x4000U; else cfg.spare &= (uint16_t)~0x4000U;
    nv_commit(); send_cmp();
  } else if (strncmp(s, "REP=", 4) == 0) {   /* PATCH-RAPORTY */
    rep_send(s[4]);
  } else if (strcmp(s, "RREP") == 0) {
    rep_clear();
  } else if (strncmp(s, "SETT=", 5) == 0) {   /* PATCH-ZEGAR: SETT=RRMMDDGGMM */
    int ok = (strlen(s) == 15), v[5] = {0, 0, 0, 0, 0};
    for (int i = 0; ok && i < 10; i++) if (s[5 + i] < '0' || s[5 + i] > '9') ok = 0;
    if (ok) for (int i = 0; i < 5; i++) v[i] = (s[5 + 2 * i] - '0') * 10 + (s[6 + 2 * i] - '0');
    if (!ok || v[0] < RTC_BUILD_Y || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > rd_mdays(v[0], v[1]) || v[3] > 23 || v[4] > 59)
      tx_line("ERR=ARG\r\n");
    else if (busy()) tx_line("ERR=BUSY\r\n");
    else {
      int r = rtc_set_dt(v[0], v[1], v[2], v[3], v[4]);
      snprintf(t, sizeof(t), "ACK=SETT,%d\r\n", r);
      tx_line(t);
    }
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
  dbg_rxb++;
  dbg_last[dbg_li++ & 15U] = c;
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
    if (c == 's' && st == ST_READY && !busy() && boot_done) { pump_set(1); manual_on = 1; manual_t0 = HAL_GetTick(); }
    if (c == 'x') {
      if (st == ST_RUN || st == ST_PAUSE) end_run(2);
      else { pump_set(0); manual_on = 0; }
    }
#endif
    snprintf(tx, sizeof(tx), "PUMP=%d\r\n", pump_on);
    break;

  case 'c':
    if (!busy()) { flow_pulses = 0; snprintf(tx, sizeof(tx), "PLS=0\r\n"); }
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


/* ===== RTC: programowy I2C na PB10 (SCL) / PB11 (SDA), open-drain ===== */
#define RT_SCL GPIO_PIN_10
#define RT_SDA GPIO_PIN_11

static void rt_dly(void) { for (volatile int i = 0; i < 20; i++) { __NOP(); } }
static void rt_scl(int h) { HAL_GPIO_WritePin(GPIOB, RT_SCL, h ? GPIO_PIN_SET : GPIO_PIN_RESET); rt_dly(); }
static void rt_sda(int h) { HAL_GPIO_WritePin(GPIOB, RT_SDA, h ? GPIO_PIN_SET : GPIO_PIN_RESET); rt_dly(); }
static int  rt_rd(void)   { return HAL_GPIO_ReadPin(GPIOB, RT_SDA) == GPIO_PIN_SET; }

static void rt_scl_release(void)
{
  uint32_t n = 2000;
  rt_scl(1);
  while (HAL_GPIO_ReadPin(GPIOB, RT_SCL) == GPIO_PIN_RESET && n--) { }
}

static void rt_init(void)
{
  GPIO_InitTypeDef g = {0};
  HAL_GPIO_WritePin(GPIOB, RT_SCL | RT_SDA, GPIO_PIN_SET);
  g.Pin = RT_SCL | RT_SDA;
  g.Mode = GPIO_MODE_OUTPUT_OD;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &g);
}

static void rt_start(void) { rt_sda(1); rt_scl_release(); rt_sda(0); rt_scl(0); }
static void rt_stop(void)  { rt_sda(0); rt_scl_release(); rt_sda(1); }

static int rt_wb(uint8_t b)   /* 1 = ACK */
{
  for (int i = 0; i < 8; i++) {
    rt_sda((b & 0x80) ? 1 : 0);
    rt_scl_release();
    rt_scl(0);
    b <<= 1;
  }
  rt_sda(1);
  rt_scl_release();
  int ack = !rt_rd();
  rt_scl(0);
  return ack;
}

static uint8_t rt_rb(int ack)
{
  uint8_t b = 0;
  rt_sda(1);
  for (int i = 0; i < 8; i++) {
    rt_scl_release();
    b = (uint8_t)((b << 1) | (rt_rd() ? 1 : 0));
    rt_scl(0);
  }
  rt_sda(ack ? 0 : 1);
  rt_scl_release();
  rt_scl(0);
  rt_sda(1);
  return b;
}

static int rt_probe(uint8_t a7)
{
  rt_start();
  int ack = rt_wb((uint8_t)(a7 << 1));
  rt_stop();
  return ack;
}

static int rt_read(uint8_t reg, uint8_t *buf, int n)
{
  rt_start();
  if (!rt_wb(0x68 << 1)) { rt_stop(); return 0; }
  if (!rt_wb(reg))       { rt_stop(); return 0; }
  rt_start();
  if (!rt_wb((0x68 << 1) | 1)) { rt_stop(); return 0; }
  for (int i = 0; i < n; i++) buf[i] = rt_rb(i < n - 1);
  rt_stop();
  return 1;
}

static int rt_write(uint8_t reg, const uint8_t *buf, int n)
{
  rt_start();
  if (!rt_wb(0x68 << 1)) { rt_stop(); return 0; }
  if (!rt_wb(reg))       { rt_stop(); return 0; }
  for (int i = 0; i < n; i++) { if (!rt_wb(buf[i])) { rt_stop(); return 0; } }
  rt_stop();
  return 1;
}

static uint8_t rt_b2d(uint8_t b) { return (uint8_t)((b >> 4) * 10 + (b & 0x0F)); }
static uint8_t rt_d2b(uint8_t d) { return (uint8_t)(((d / 10) << 4) | (d % 10)); }

static uint64_t rt_key(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s)
{
  return ((((((uint64_t)y * 100 + mo) * 100 + d) * 100 + h) * 100 + mi) * 100 + s);
}

#if RTC_TEST
/* PC13 aktywna stanem niskim. Cykl 3 s: 0-600 ms dlugie swiatlo (start), od 1300 ms wzor:
   1 wolne = brak ACK z 0x68 i 0x57
   3 szybkie = tylko EEPROM 0x57 (DS3231 nie odpowiada)
   2 szybkie = DS3231 chodzi, czas zachowany (nie ustawialem go przy tym starcie)
   4 szybkie = czas ustawiony z czasu kompilacji przy tym starcie (pierwszy raz albo bateria padla)
   5 szybkich = DS3231 odpowiada, ale sekundy nie przyrastaja (oscylator stoi) */
static void rtc_test_step(void)
{
  static uint32_t cyc0 = 0;
  static uint8_t init = 0, code = 1, setnow = 0, sampB = 0, secA = 0xFF;
  uint32_t now = HAL_GetTick();

  if (!init) { init = 1; cyc0 = now - 3000U; rt_init(); }

  if ((uint32_t)(now - cyc0) >= 3000U) {
    cyc0 = now;
    sampB = 0;
    secA = 0xFF;
    if (!rt_probe(0x68)) {
      code = rt_probe(0x57) ? 3 : 1;
    } else {
      uint8_t r[7], st = 0;
      if (!rt_read(0x00, r, 7) || !rt_read(0x0F, &st, 1)) {
        code = 1;
      } else {
        uint8_t h12 = (r[2] & 0x40) ? 1 : 0;
        uint64_t k = rt_key(rt_b2d(r[6]), rt_b2d(r[5] & 0x1F), rt_b2d(r[4]),
                            rt_b2d(r[2] & 0x3F), rt_b2d(r[1]), rt_b2d(r[0] & 0x7F));
        uint64_t kb = rt_key(RTC_BUILD_Y, RTC_BUILD_MO, RTC_BUILD_D,
                             RTC_BUILD_H, RTC_BUILD_MI, RTC_BUILD_S);
        if ((st & 0x80) || h12 || k < kb) {
          uint8_t w[7] = { rt_d2b(RTC_BUILD_S), rt_d2b(RTC_BUILD_MI), rt_d2b(RTC_BUILD_H),
                           RTC_BUILD_DOW, rt_d2b(RTC_BUILD_D), rt_d2b(RTC_BUILD_MO),
                           rt_d2b(RTC_BUILD_Y) };
          rt_write(0x00, w, 7);
          st &= (uint8_t)~0x80;
          rt_write(0x0F, &st, 1);
          setnow = 1;
          rt_read(0x00, r, 7);
        }
        secA = (uint8_t)(r[0] & 0x7F);
        code = setnow ? 4 : 2;
      }
    }
  }

  uint32_t t = now - cyc0;

  if (!sampB && t >= 1200U && secA != 0xFF) {
    uint8_t r[7];
    sampB = 1;
    if (rt_read(0x00, r, 7) && (uint8_t)(r[0] & 0x7F) == secA) code = 5;
  }

  int on = 0;
  if (t < 600U) on = 1;
  else if (t >= 1300U) {
    uint32_t u = t - 1300U;
    if (code == 1) on = (u < 700U);
    else { uint32_t k = u / 300U; on = (k < code && (u % 300U) < 120U); }
  }
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}
#endif /* RTC_TEST */

/* ===== RTC: raz na sekunde TIME=RRRR-MM-DD GG:MM:SS do ekranu (TIME=-- gdy blad) ===== */
static void rtc_app_step(void)
{
#if !RTC_TEST
  static uint32_t t0 = 0;
  static uint8_t init = 0;
  uint32_t now = HAL_GetTick();
  if (!init) { init = 1; rt_init(); t0 = now - 1000U; }
  if ((uint32_t)(now - t0) < 1000U) return;
  if (__HAL_UART_GET_FLAG(&huart2, UART_FLAG_RXNE)) return;
  t0 = now;
  uint8_t r[7];
  char t[40];
  if (rt_read(0x00, r, 7) && !(r[2] & 0x40)) {
    { uint8_t yy = rt_b2d(r[6]), mo = rt_b2d(r[5] & 0x1F), dd = rt_b2d(r[4]);   /* PATCH-RAPORTY */
      rep_cur_date = (yy >= RTC_BUILD_Y && yy <= 99 && mo >= 1 && mo <= 12 && dd >= 1 && dd <= rd_mdays(yy, mo))
                     ? rd_make(yy, mo, dd) : 0; }
    snprintf(t, sizeof(t), "TIME=20%02u-%02u-%02u %02u:%02u:%02u\n",
             (unsigned)rt_b2d(r[6]), (unsigned)rt_b2d(r[5] & 0x1F), (unsigned)rt_b2d(r[4]),
             (unsigned)rt_b2d(r[2] & 0x3F), (unsigned)rt_b2d(r[1]), (unsigned)rt_b2d(r[0] & 0x7F));
  } else {
    rep_cur_date = 0;   /* PATCH-RAPORTY */
    snprintf(t, sizeof(t), "TIME=--\n");
  }
  tx_line(t);
#endif
}


/* PATCH-ZEGAR: ustawienie zegara DS3231 (24 h, sekundy = 0) i wyczyszczenie flagi OSF */
static int rtc_set_dt(int yy, int mo, int dd, int hh, int mi)
{
  uint8_t w[7], r[7], st = 0;
  int32_t dn = rd_dn(yy, mo, dd);
  w[0] = 0;
  w[1] = rt_d2b((uint8_t)mi);
  w[2] = rt_d2b((uint8_t)hh);
  w[3] = (uint8_t)((dn + 5) % 7 + 1);          /* 1 = poniedzialek */
  w[4] = rt_d2b((uint8_t)dd);
  w[5] = rt_d2b((uint8_t)mo);
  w[6] = rt_d2b((uint8_t)yy);
  if (!rt_write(0x00, w, 7)) return 0;
  if (rt_read(0x0F, &st, 1) && (st & 0x80)) { st &= (uint8_t)~0x80; rt_write(0x0F, &st, 1); }
  if (!rt_read(0x00, r, 7)) return 0;
  if (rt_b2d(r[6]) != yy || rt_b2d(r[5] & 0x1F) != mo) return 0;
  rep_cur_date = rd_make(yy, mo, dd);
  if (rep_today_date > rep_cur_date && rep_today_ml == 0) rep_today_date = rep_cur_date;
  return 1;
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
