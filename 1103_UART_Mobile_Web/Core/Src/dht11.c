/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : dht11.c
  * @brief          : DHT11 on PC13, EXTI edge capture + DWT pulse width (Lab04)
  *
  * The PPT requires: PC13 edge interrupt records the high-pulse width with DWT.
  * DHT11 frame: 80us low + 80us high response, then 40 bits.
  * Each bit: 50us low + (26~28us high = 0, ~70us high = 1).
  ******************************************************************************
  */
/* USER CODE END Header */

#include "dht11.h"

#define DHT_PORT        GPIOC
#define DHT_PIN         GPIO_PIN_13
#define DHT_CYCLES_US   (SystemCoreClock / 1000000U)

/* Capture states */
#define DHT_ST_IDLE          0U
#define DHT_ST_RESP_FALL     1U  /* waiting for response low  */
#define DHT_ST_RESP_RISE     2U  /* waiting for response low end  */
#define DHT_ST_RESP_FALL2    3U  /* waiting for response high end  */
#define DHT_ST_BIT_RISE      4U  /* waiting for bit low end  */
#define DHT_ST_BIT_FALL      5U  /* waiting for bit high end  */

static volatile uint8_t  s_state = DHT_ST_IDLE;
static volatile uint32_t s_last = 0;
static volatile uint8_t  s_bitIndex = 0;
static volatile uint8_t  s_bytes[5];
static volatile uint8_t  s_ready = 0;
static volatile DHT11_Data s_data;

static void DHT_DelayUs(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * DHT_CYCLES_US;
    while ((DWT->CYCCNT - start) < ticks)
    {
    }
}

void DHT11_Init(void)
{
    GPIO_InitTypeDef gpio;

    /* Enable DWT cycle counter */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();

    gpio.Pin = DHT_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;      /* R25 4.7k external pull-up */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(DHT_PORT, &gpio);

    HAL_Delay(2000);              /* DHT11 power-on settling, PPT slide 16 */
}

void DHT11_Start(void)
{
    GPIO_InitTypeDef gpio;

    /* Mask EXTI line while we drive the line ourselves */
    __HAL_GPIO_EXTI_CLEAR_IT(DHT_PIN);
    EXTI->IMR &= ~(1UL << 13);

    {
        uint8_t i;
        for (i = 0; i < 5; i++) s_bytes[i] = 0;
    }
    s_state = DHT_ST_IDLE;
    s_bitIndex = 0;
    s_ready = 0;
    s_data.valid = 0;

    /* Master start signal: >= 18 ms low */
    gpio.Pin = DHT_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(DHT_PORT, &gpio);
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_RESET);
    HAL_Delay(18);
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_SET);
    DHT_DelayUs(30);

    /* HAL_GPIO_Init enables the EXTI line inside the call, and the sensor may
       already have pulled the line low by the time it returns. Ignore edges
       during the switch (IDLE), then decide from the actual pin level which
       edge to wait for. Otherwise the response falling edge is lost and the
       bit decoder shifts by one phase. */
    s_state = DHT_ST_IDLE;

    gpio.Pin = DHT_PIN;
    gpio.Mode = GPIO_MODE_IT_RISING_FALLING;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(DHT_PORT, &gpio);

    s_last = DWT->CYCCNT;
    s_state = (HAL_GPIO_ReadPin(DHT_PORT, DHT_PIN) == GPIO_PIN_RESET) ?
              DHT_ST_RESP_RISE : DHT_ST_RESP_FALL;
    EXTI->IMR |= (1UL << 13);
}

/* Abort a pending capture (no response / timeout). The line stays input with
   EXTI masked until the next scheduled start, so a late edge cannot corrupt
   the next frame. */
void DHT11_Cancel(void)
{
    __HAL_GPIO_EXTI_CLEAR_IT(DHT_PIN);
    EXTI->IMR &= ~(1UL << 13);
    s_state = DHT_ST_IDLE;
    s_bitIndex = 0;
    s_ready = 0;
    s_data.valid = 0;
}

uint8_t DHT11_IsReady(void)
{
    return s_ready;
}

DHT11_Data DHT11_GetData(void)
{
    return s_data;
}

void DHT11_EXTI_Callback(void)
{
    uint32_t now = DWT->CYCCNT;
    uint32_t width = now - s_last;

    if (s_state == DHT_ST_IDLE)
    {
        s_last = now;
        return;
    }

    s_last = now;

    switch (s_state)
    {
        case DHT_ST_RESP_FALL:
            /* DHT pulls the line low: start of response */
            s_state = DHT_ST_RESP_RISE;
            break;

        case DHT_ST_RESP_RISE:
            /* Response low (~80us) ends, response high begins */
            if (width < 30U * DHT_CYCLES_US || width > 150U * DHT_CYCLES_US)
            {
                s_state = DHT_ST_IDLE;
                return;
            }
            s_state = DHT_ST_RESP_FALL2;
            break;

        case DHT_ST_RESP_FALL2:
            /* Response high (~80us) ends, first data bit low begins */
            if (width < 30U * DHT_CYCLES_US || width > 150U * DHT_CYCLES_US)
            {
                s_state = DHT_ST_IDLE;
                return;
            }
            s_bitIndex = 0;
            s_state = DHT_ST_BIT_RISE;
            break;

        case DHT_ST_BIT_RISE:
            /* Data bit low (~50us) ends */
            s_state = DHT_ST_BIT_FALL;
            break;

        case DHT_ST_BIT_FALL:
        {
            uint8_t bit = (width > 45U * DHT_CYCLES_US) ? 1U : 0U;
            uint8_t idx = s_bitIndex;
            if (idx < 40U)
            {
                if (bit)
                {
                    s_bytes[idx / 8U] |= (uint8_t)(1U << (7U - (idx % 8U)));
                }
                s_bitIndex = (uint8_t)(idx + 1U);
            }
            if (s_bitIndex >= 40U)
            {
                uint8_t sum = (uint8_t)(s_bytes[0] + s_bytes[1] + s_bytes[2] + s_bytes[3]);
                if (sum == s_bytes[4])
                {
                    s_data.hum_int = s_bytes[0];
                    s_data.hum_dec = s_bytes[1];
                    s_data.temp_dec = (uint8_t)(s_bytes[3] & 0x7FU);
                    s_data.temp_int = (int8_t)((s_bytes[3] & 0x80U) ?
                                               -(int8_t)s_bytes[2] : (int8_t)s_bytes[2]);
                    s_data.valid = 1;
                }
                else
                {
                    s_data.valid = 0;
                }
                s_ready = 1;
                s_state = DHT_ST_IDLE;
                EXTI->IMR &= ~(1UL << 13);
            }
            else
            {
                s_state = DHT_ST_BIT_RISE;
            }
            break;
        }

        default:
            s_state = DHT_ST_IDLE;
            break;
    }
}
