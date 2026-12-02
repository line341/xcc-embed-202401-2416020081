/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Lab07 - serial telemetry gateway + DHT11 + LCD
  *
  *  Device -> PC (USART1 TX, LF terminated text):
  *    Hello World\n
  *    ENV,<seq>,<temp>,<hum>,OK\n
  *    ERR,DHT11,<code>\n
  *    ACK,<cumulative-count>\n        (one per received byte)
  *    TIME,OK\n | TIME,INVALID\n      (after each 7-byte group)
  *  PC -> Device: raw 7 bytes [yy,mm,dd,week,hh,mi,ss], no frame header.
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "lcd.h"
#include "dht11.h"
#include "usart.h"
#include "tim.h"
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct
{
    uint8_t year;   /* 0-99 -> 2000-2099 */
    uint8_t mon;
    uint8_t day;
    uint8_t week;   /* 1=Mon ... 7=Sun */
    uint8_t hour;
    uint8_t min;
    uint8_t sec;
} DateTime_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define DHT_POLL_MS      2000U
#define DHT_TIMEOUT_MS   150U
#define LCD_REFRESH_MS   500U
#define LED_TOGGLE_MS    500U
/* USER CODE END PD */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */
static DateTime_t s_dt = {26U, 12U, 1U, 2U, 14U, 30U, 0U};
static uint8_t  s_packet[7];
static uint8_t  s_pos = 0;          /* receive position, independent of ACK count */
static uint8_t  s_status = 0;       /* 0=wait, 1=ok, 2=invalid */
static uint8_t  s_envSeq = 0;       /* 0..255, wraps (host detects rollback) */
static DHT11_Data s_dht;
static uint8_t  s_dhtValid = 0;     /* last valid reading is kept on failure */
static uint8_t  s_dhtErr = 0;
static uint8_t  s_dhtPending = 0;
static uint16_t s_dhtStartMs = 0;
static uint8_t  s_ackShown = 0;

/* PE0 key: short press selects hour/minute/off, long press adds 1.
   Timing uses the TIM7 1 ms scheduler, no blocking wait. */
static volatile uint16_t s_keyDownMs = 0;
static volatile uint16_t s_keyReleaseMs = 0;
static volatile uint8_t  s_keyMode = 0;   /* 0=off, 1=hour, 2=minute */

static const char *s_weekName[7] = {
    "\xE4\xB8\x80", "\xE4\xBA\x8C", "\xE4\xB8\x89", "\xE5\x9B\x9B",
    "\xE4\xBA\x94", "\xE5\x85\xAD", "\xE6\x97\xA5"
};
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
/* USER CODE BEGIN PFP */
static uint8_t IsLeapYear(uint16_t y);
static uint8_t DaysInMonth(uint8_t mon, uint8_t year);
static uint8_t PacketIsValid(const uint8_t *p);
static void ProcessRxBytes(void);
static void ClockTick(void);
static void SendEnv(void);
static void SendErr(uint8_t code);
static void DrawScreen(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static uint8_t IsLeapYear(uint16_t y)
{
    return (uint8_t)(((y % 4U == 0U) && (y % 100U != 0U)) || (y % 400U == 0U));
}

static uint8_t DaysInMonth(uint8_t mon, uint8_t year)
{
    static const uint8_t days[12] = {31U,28U,31U,30U,31U,30U,
                                     31U,31U,30U,31U,30U,31U};
    if (mon < 1U || mon > 12U) return 0U;
    if (mon == 2U && IsLeapYear((uint16_t)(2000U + year))) return 29U;
    return days[mon - 1U];
}

/* Same range checks as the previous experiment. Month is checked before the
   month-day table, week before the weekday-name table. */
static uint8_t PacketIsValid(const uint8_t *p)
{
    if (p[1] < 1U || p[1] > 12U) return 0U;
    if (p[2] < 1U || p[2] > DaysInMonth(p[1], p[0])) return 0U;
    if (p[3] < 1U || p[3] > 7U) return 0U;
    if (p[4] > 23U || p[5] > 59U || p[6] > 59U) return 0U;
    return 1U;
}

/* The ACK is a text line now (ACK,<n>\n), not the old single raw count byte.
   ACK is emitted before TIME so the host can count ACKs up to TIME,INVALID. */
static void ProcessRxBytes(void)
{
    uint8_t b;

    while (UART_QueuePop(&b))
    {
        UART_AckLine();
        s_packet[s_pos] = b;
        s_pos++;
        if (s_pos >= 7U)
        {
            s_pos = 0U;
            if (PacketIsValid(s_packet))
            {
                s_dt.year = s_packet[0];
                s_dt.mon  = s_packet[1];
                s_dt.day  = s_packet[2];
                s_dt.week = s_packet[3];
                s_dt.hour = s_packet[4];
                s_dt.min  = s_packet[5];
                s_dt.sec  = s_packet[6];
                s_status = 1U;
                UART_SendLine("TIME,OK");
            }
            else
            {
                s_status = 2U;     /* keep the previous clock value */
                UART_SendLine("TIME,INVALID");
            }
        }
    }
}

/* TIM6: advance hh:mm:ss once per second. Date stays unchanged (no RTC). */
static void ClockTick(void)
{
    if (!g_secTick) return;
    g_secTick = 0;

    s_dt.sec++;
    if (s_dt.sec >= 60U)
    {
        s_dt.sec = 0U;
        s_dt.min++;
        if (s_dt.min >= 60U)
        {
            s_dt.min = 0U;
            s_dt.hour++;
            if (s_dt.hour >= 24U) s_dt.hour = 0U;
        }
    }
}

static void SendEnv(void)
{
    char buf[64];

    s_envSeq = (uint8_t)(s_envSeq + 1U);
    snprintf(buf, sizeof(buf), "ENV,%u,%d.%d,%u.%d,OK\n",
             (unsigned)s_envSeq,
             (int)s_dht.temp_int, (unsigned)s_dht.temp_dec,
             (unsigned)s_dht.hum_int, (unsigned)s_dht.hum_dec);
    UART_SendLine(buf);
}

static void SendErr(uint8_t code)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "ERR,DHT11,%u\n", (unsigned)code);
    UART_SendLine(buf);
}

/* PE0 is the on-board key (EXTI0, external pull-up, active low). */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    uint16_t now;

    if (GPIO_Pin != GPIO_PIN_0) return;
    now = g_msTick;

    if (HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_0) == GPIO_PIN_RESET)
    {
        if ((uint16_t)(now - s_keyReleaseMs) < 200U) return;  /* debounce */
        s_keyDownMs = now;
    }
    else
    {
        uint16_t held;
        if (s_keyDownMs == 0U) return;
        held = (uint16_t)(now - s_keyDownMs);
        s_keyDownMs = 0U;
        s_keyReleaseMs = now;

        if (held >= 800U)
        {
            if (s_keyMode == 1U)      s_dt.hour = (uint8_t)((s_dt.hour + 1U) % 24U);
            else if (s_keyMode == 2U) s_dt.min  = (uint8_t)((s_dt.min + 1U) % 60U);
        }
        else
        {
            s_keyMode = (uint8_t)(s_keyMode >= 2U ? 0U : s_keyMode + 1U);
        }
    }
}

/* Fixed regions only; no full-screen clear. */
static void DrawScreen(void)
{
    char buf[80];
    const char *status;

    LCD_FillRect(0U, 0U, LCD_WIDTH, 116U, LCD_COLOR_WHITE);
    LCD_DrawTextCentered(0U, 24U, LCD_WIDTH,
        "\xE4\xB8\xB2\xE5\x8F\xA3\xE6\xA0\xA1\xE6\x97\xB6\xE4\xB8\x8E\xE6\xB8\xA9\xE6\xB9\xBF\xE5\xBA\xA6\xE7\x9B\x91\xE6\xB5\x8B",
        16U, LCD_COLOR_BLUE, LCD_COLOR_WHITE);
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
             (int)s_dt.hour, (int)s_dt.min, (int)s_dt.sec);
    LCD_DrawText(80U, 64U, buf, 32U, LCD_COLOR_RED, LCD_COLOR_WHITE);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d \xE6\x98\x9F\xE6\x9C\x9F%s",
             (int)(2000U + s_dt.year), (int)s_dt.mon, (int)s_dt.day,
             s_weekName[s_dt.week - 1U]);
    LCD_DrawTextCentered(0U, 100U, LCD_WIDTH, buf, 16U,
                         LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    LCD_FillRect(0U, 116U, LCD_WIDTH, 124U, LCD_COLOR_BLUE);

    if (s_dhtValid)
    {
        snprintf(buf, sizeof(buf), "\xE6\xB8\xA9\xE5\xBA\xA6 %d.%d C",
                 (int)s_dht.temp_int, (int)s_dht.temp_dec);
    }
    else
    {
        snprintf(buf, sizeof(buf), "\xE6\xB8\xA9\xE5\xBA\xA6 --.- C");
    }
    LCD_DrawText(24U, 120U, buf, 24U, LCD_COLOR_YELLOW, LCD_COLOR_BLUE);

    if (s_dhtValid)
    {
        snprintf(buf, sizeof(buf), "\xE6\xB9\xBF\xE5\xBA\xA6 %u.%u %%",
                 (unsigned)s_dht.hum_int, (unsigned)s_dht.hum_dec);
    }
    else
    {
        snprintf(buf, sizeof(buf), "\xE6\xB9\xBF\xE5\xBA\xA6 --.- %%");
    }
    LCD_DrawText(24U, 144U, buf, 24U, LCD_COLOR_YELLOW, LCD_COLOR_BLUE);

    snprintf(buf, sizeof(buf), "ACK %3u  ENV %3u",
             (unsigned)s_ackShown, (unsigned)s_envSeq);
    LCD_DrawText(24U, 180U, buf, 16U, LCD_COLOR_WHITE, LCD_COLOR_BLUE);

    if (s_status == 1U)      status = "\xE6\xA0\xA1\xE6\x97\xB6\xE6\x88\x90\xE5\x8A\x9F";
    else if (s_status == 2U) status = "\xE6\xA0\xA1\xE6\x97\xB6\xE5\xA4\xB1\xE8\xB4\xA5";
    else                     status = "\xE7\xAD\x89\xE5\xBE\x85\xE6\xA0\xA1\xE6\x97\xB6";
    snprintf(buf, sizeof(buf), "\xE7\x8A\xB6\xE6\x80\x81 %s%s", status,
             s_dhtErr ? " / ERR" : "");
    LCD_DrawText(24U, 200U, buf, 16U, LCD_COLOR_WHITE, LCD_COLOR_BLUE);

    if (s_keyMode == 1U)
    {
        LCD_DrawText(200U, 200U, "\xE8\xB0\x83\xE6\x97\xB6\x3A\xE6\x97\xB6",
                     16U, LCD_COLOR_YELLOW, LCD_COLOR_BLUE);
    }
    else if (s_keyMode == 2U)
    {
        LCD_DrawText(200U, 200U, "\xE8\xB0\x83\xE6\x97\xB6\x3A\xE5\x88\x86",
                     16U, LCD_COLOR_YELLOW, LCD_COLOR_BLUE);
    }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */
  uint16_t lastDhtMs = 0U;
  uint16_t lastLcdMs = 0U;
  uint16_t lastLedMs = 0U;
  uint16_t now;
  /* USER CODE END 1 */

  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_TIM6_Init();
  MX_TIM7_Init();

  /* USER CODE BEGIN 2 */
  /* Boot marker: the host uses it to detect a device reset and clear the
     previous calibration hint. It must never be parsed as a measurement. */
  UART_SendLine("Hello World");

  __HAL_RCC_GPIOF_CLK_ENABLE();
  GPIO_InitTypeDef hbGpio = {0};
  hbGpio.Pin = GPIO_PIN_0;
  hbGpio.Mode = GPIO_MODE_OUTPUT_PP;
  hbGpio.Pull = GPIO_NOPULL;
  hbGpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOF, &hbGpio);

  LCD_Init();
  DHT11_Init();                 /* 2 s power-on settling */
  UART_StartReceive();
  DrawScreen();
  DHT11_Start();
  s_dhtPending = 1U;
  s_dhtStartMs = g_msTick;
  /* USER CODE END 2 */

  while (1)
  {
    /* USER CODE BEGIN 3 */
    ProcessRxBytes();
    s_ackShown = UART_GetAck();
    ClockTick();
    now = g_msTick;

    if ((uint16_t)(now - lastDhtMs) >= DHT_POLL_MS)
    {
        lastDhtMs = now;
        if (s_dhtPending)
        {
            DHT11_Cancel();
            s_dhtPending = 0U;
            SendErr(1U);
        }
        DHT11_Start();
        s_dhtPending = 1U;
        s_dhtStartMs = now;
    }

    if (s_dhtPending && DHT11_IsReady())
    {
        DHT11_Data d;
        s_dhtPending = 0U;
        d = DHT11_GetData();
        if (d.valid)
        {
            s_dht = d;
            s_dhtValid = 1U;
            s_dhtErr = 0U;
            SendEnv();
        }
        else
        {
            s_dhtErr = 1U;       /* keep the last valid reading on screen */
            SendErr(3U);
        }
    }
    else if (s_dhtPending &&
             (uint16_t)(now - s_dhtStartMs) >= DHT_TIMEOUT_MS)
    {
        s_dhtPending = 0U;
        DHT11_Cancel();
        s_dhtErr = 1U;
        SendErr(1U);
    }

    if ((uint16_t)(now - lastLcdMs) >= LCD_REFRESH_MS)
    {
        lastLcdMs = now;
        DrawScreen();
    }

    if ((uint16_t)(now - lastLedMs) >= LED_TOGGLE_MS)
    {
        lastLedMs = now;
        HAL_GPIO_TogglePin(GPIOF, GPIO_PIN_0);
    }
    /* USER CODE END 3 */
  }
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /* HSI 16 MHz -> PLL 168 MHz, no external crystal needed. */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_6|GPIO_PIN_7, GPIO_PIN_SET);

  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14
                          |GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_11
                          |GPIO_PIN_14|GPIO_PIN_15|GPIO_PIN_0|GPIO_PIN_1
                          |GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = GPIO_PIN_6|GPIO_PIN_7;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /* PE0 key for manual clock adjustment */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  HAL_NVIC_SetPriority(EXTI0_IRQn, 4, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}
#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
