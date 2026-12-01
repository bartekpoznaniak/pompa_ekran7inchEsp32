/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  * BP3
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
/* USER CODE END Includes */

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* PATCH-DOZOWNIK PD */
#define NBTN 8
#define NLED 8
#define LIGHT_ON  GPIO_PIN_SET      /* ZMIEN jesli lampka aktywna niskim */
#define LIGHT_OFF GPIO_PIN_RESET
#define PUMP_PORT GPIOB             /* TODO: ustaw pin stycznika pompy */
#define PUMP_PIN  GPIO_PIN_15       /* wg schematu: stycznik pompy PB15 */
#define PUMP_ON   GPIO_PIN_SET
#define PUMP_OFF  GPIO_PIN_RESET
#define NOFLOW_MS 5000U
#define TEST_MODE 1   /* PATCH-TEST: 1=test lampek/impulsow, 0=normalna praca */
typedef struct { GPIO_TypeDef *p; uint16_t n; } Pin_t;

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

/* PATCH-DOZOWNIK PV */
static const Pin_t btn[NBTN] = {
 {GPIOA,GPIO_PIN_6},{GPIOB,GPIO_PIN_1},{GPIOB,GPIO_PIN_4},{GPIOB,GPIO_PIN_6},
 {GPIOA,GPIO_PIN_0},{GPIOA,GPIO_PIN_4},{GPIOA,GPIO_PIN_10},{GPIOA,GPIO_PIN_8}};
static const Pin_t led[NLED] = {
 {GPIOB,GPIO_PIN_0},{GPIOB,GPIO_PIN_3},{GPIOB,GPIO_PIN_5},{GPIOB,GPIO_PIN_7},
 {GPIOA,GPIO_PIN_1},{GPIOA,GPIO_PIN_5},{GPIOA,GPIO_PIN_7},{GPIOA,GPIO_PIN_9}};
static uint32_t ml_set[NBTN] = {500,500,500,500,500,500,500,500};
static uint8_t  btn_prev[NBTN], btn_cnt[NBTN];
static volatile uint32_t flow_pulses = 0;
static uint32_t pulses_per_l = 1000;
static int8_t   run_idx = -1;
static uint32_t run_target, run_last_pulse_tick, run_last_report;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */
static void handle_cmd(UART_HandleTypeDef *h, uint8_t c);

/* PATCH-DOZOWNIK PFP */
static void app_init(void);
static void app_poll(void);
static void run_start(int i);
static void run_stop(int done);
static void tx_line(const char *s);
static void pump_set(uint8_t on);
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
	uint8_t rx1;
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
  HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL);
  app_init();

    uint8_t hello[] = "Hello z STM32F103\r\n";

    HAL_UART_Transmit(&huart1, hello, sizeof(hello) - 1, 100);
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

      if (HAL_UART_Receive(&huart1, &rx1, 1, 0) == HAL_OK)
      {
        handle_cmd(&huart1, rx1);
      }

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

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* PATCH-DOZOWNIK FUNCS */
static void tx_line(const char *s)
{
  HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)strlen(s), 50);
  HAL_UART_Transmit(&huart2, (uint8_t *)s, (uint16_t)strlen(s), 50);
}

static void pump_set(uint8_t on)
{
  HAL_GPIO_WritePin(PUMP_PORT, PUMP_PIN, on ? PUMP_ON : PUMP_OFF);
  pump_on = on;
}

static void app_init(void)
{
  GPIO_InitTypeDef g = {0};
  __HAL_RCC_AFIO_CLK_ENABLE();
  __HAL_AFIO_REMAP_SWJ_NOJTAG();           /* zwalnia PB3/PB4, zostaje SWD */
  g.Mode = GPIO_MODE_INPUT; g.Pull = GPIO_PULLUP;
  for (int i = 0; i < NBTN; i++) { g.Pin = btn[i].n; HAL_GPIO_Init(btn[i].p, &g); btn_prev[i] = 1; }
  g.Mode = GPIO_MODE_OUTPUT_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW;
  for (int i = 0; i < NLED; i++) {
    HAL_GPIO_WritePin(led[i].p, led[i].n, LIGHT_ON);
    g.Pin = led[i].n; HAL_GPIO_Init(led[i].p, &g);
  }
  HAL_GPIO_WritePin(PUMP_PORT, PUMP_PIN, PUMP_OFF);
  g.Pin = PUMP_PIN; HAL_GPIO_Init(PUMP_PORT, &g);
  g.Pin = GPIO_PIN_11; g.Mode = GPIO_MODE_IT_FALLING; g.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &g);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* Jesli CubeMX wygeneruje wlasny EXTI15_10_IRQHandler w stm32f1xx_it.c, usun ten ponizej */
void EXTI15_10_IRQHandler(void) { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_11); }
void HAL_GPIO_EXTI_Callback(uint16_t pin) { if (pin == GPIO_PIN_11) flow_pulses++; }

static void run_start(int i)
{
  char t[40];
  if (run_idx >= 0) return;
  run_idx = (int8_t)i;
  flow_pulses = 0;
  run_target = (uint32_t)(((uint64_t)ml_set[i] * pulses_per_l) / 1000U);
  run_last_pulse_tick = run_last_report = HAL_GetTick();
  pump_set(1);
  snprintf(t, sizeof(t), "RUN=%d,%lu\r\n", i, (unsigned long)ml_set[i]);
  tx_line(t);
}

static void run_stop(int done)
{
  char t[40];
  pump_set(0);
  if (run_idx >= 0 && run_idx < NLED) HAL_GPIO_WritePin(led[run_idx].p, led[run_idx].n, LIGHT_ON);
  if (done) snprintf(t, sizeof(t), "DONE=%d\r\n", run_idx);
  else      snprintf(t, sizeof(t), "ERR=NOFLOW\r\n");
  tx_line(t);
  run_idx = -1;
}


/* PATCH-TEST BLOCK */
static void test_press(int i);
static void test_tick(uint32_t now);
static uint8_t blink_en[NLED] = {1,1,1,1,1,1,1,1};
static uint8_t blink_ph = 0;
static uint32_t blink_on_tick = 0;

static void test_press(int i)
{
  char t[24];
  /* PATCH-V2: 8 s po starcie ignoruj przyciski (test samych wyjsc); potem ignoruj OFF i 150 ms po wlaczeniu zasilania */
  if (HAL_GetTick() < 8000U) return;
  if (i < NLED && blink_en[i] && (!blink_ph || (HAL_GetTick() - blink_on_tick) < 150U)) return;
  if (i < NLED) {
    blink_en[i] ^= 1U;
    if (!blink_en[i]) HAL_GPIO_WritePin(led[i].p, led[i].n, LIGHT_ON);
    snprintf(t, sizeof(t), "TB=%d,%d\r\n", i, blink_en[i]);
  } else {
    snprintf(t, sizeof(t), "TB=%d,-\r\n", i);
  }
  tx_line(t);
}

static void test_tick(uint32_t now)
{
  static uint32_t t_bl = 0, t_pl = 0, last_pls = 0xFFFFFFFFU;
  static uint16_t last_mask = 0xFFFFU;
  char t[32];
  if (now - t_bl >= 250U) {
    t_bl = now; blink_ph ^= 1U;
    if (blink_ph) blink_on_tick = now;
    for (int i = 0; i < NLED; i++)
      if (blink_en[i]) HAL_GPIO_WritePin(led[i].p, led[i].n, blink_ph ? LIGHT_ON : LIGHT_OFF);
  }
  uint16_t m = 0;
  for (int i = 0; i < NBTN; i++) if (btn_prev[i] == GPIO_PIN_RESET) m |= (uint16_t)(1U << i);
  if (m != last_mask) { last_mask = m; snprintf(t, sizeof(t), "BM=%03X\r\n", m); tx_line(t); }
  if (now - t_pl >= 100U) {
    uint32_t p = flow_pulses;
    t_pl = now;
    if (p != last_pls) { last_pls = p; snprintf(t, sizeof(t), "PLS=%lu\r\n", (unsigned long)p); tx_line(t); }
  }
}

static void app_poll(void)
{
  static uint32_t t_btn = 0, t_blink = 0, last_cnt = 0;
  uint32_t now = HAL_GetTick();

  if (now - t_btn >= 5U) {
    t_btn = now;
    for (int i = 0; i < NBTN; i++) {
      uint8_t s = (uint8_t)HAL_GPIO_ReadPin(btn[i].p, btn[i].n);
      if (s == btn_prev[i]) btn_cnt[i] = 0;
      else if (++btn_cnt[i] >= 4) {
        btn_prev[i] = s; btn_cnt[i] = 0;
        if (s == GPIO_PIN_RESET) {
          char t[16]; snprintf(t, sizeof(t), "BTN=%d\r\n", i); tx_line(t);
          if (TEST_MODE) test_press(i); else          run_start(i);
        }
      }
    }
  }

  if (TEST_MODE) test_tick(now);

  if (run_idx >= 0) {
    uint32_t p = flow_pulses;
    if (p != last_cnt) { last_cnt = p; run_last_pulse_tick = now; }
    if (run_idx < NLED && now - t_blink >= 250U) {
      t_blink = now; HAL_GPIO_TogglePin(led[run_idx].p, led[run_idx].n);
    }
    if (p >= run_target) run_stop(1);
    else if (now - run_last_pulse_tick > NOFLOW_MS) run_stop(0);
    else if (now - run_last_report >= 200U) {
      char t[48];
      run_last_report = now;
      snprintf(t, sizeof(t), "FLOW=%lu,%lu\r\n",
               (unsigned long)(((uint64_t)p * 1000U) / pulses_per_l), (unsigned long)ml_set[run_idx]);
      tx_line(t);
    }
  }
}
static void handle_cmd(UART_HandleTypeDef *h, uint8_t c)
{
    char tx[64];
    tx[0] = '\0';

    switch (c)
    {
    case 'p':
        snprintf(tx, sizeof(tx), "PONG\r\n");
        break;

    case 'z':
        __HAL_TIM_SET_COUNTER(&htim3, 0);
        snprintf(tx, sizeof(tx), "ENC=0\r\n");
        break;

    case 'u':
        __HAL_TIM_SET_COUNTER(&htim3, __HAL_TIM_GET_COUNTER(&htim3) + 10);
        snprintf(tx, sizeof(tx), "ENC=%d\r\n", (int16_t)__HAL_TIM_GET_COUNTER(&htim3));
        break;

    case 'd':
        __HAL_TIM_SET_COUNTER(&htim3, __HAL_TIM_GET_COUNTER(&htim3) - 10);
        snprintf(tx, sizeof(tx), "ENC=%d\r\n", (int16_t)__HAL_TIM_GET_COUNTER(&htim3));
        break;

    case 'e':
        snprintf(tx, sizeof(tx), "ENC=%d\r\n", (int16_t)__HAL_TIM_GET_COUNTER(&htim3));
        break;


    case 's':
    case 'x':
    case 'q':
    if (c == 's') pump_set(1);
    if (c == 'x') pump_set(0);
    snprintf(tx, sizeof(tx), "PUMP=%d\r\n", pump_on);
    break;


    case 'c':
        flow_pulses = 0;
        snprintf(tx, sizeof(tx), "PLS=0\r\n");
        break;

    case 'i': /* PATCH-FIX2 diag */
        snprintf(tx, sizeof(tx), "DBG A11=%d PLS=%lu A=%04X B=%04X\r\n",
                 (int)HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_11), (unsigned long)flow_pulses,
                 (unsigned)GPIOA->ODR, (unsigned)GPIOB->ODR);
        break;

    case 'h':
        snprintf(tx, sizeof(tx), "p e z u d h\r\n");
        break;

    case '\r':
    case '\n':
        break;


    default:
        snprintf(tx, sizeof(tx), "ERR 0x%02X\r\n", c);
        break;


//    default:
//        if (c >= 0x20 && c <= 0x7E)
//            snprintf(tx, sizeof(tx), "ERR 0x%02X\r\n", c);
//        break;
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
