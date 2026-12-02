/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : tim.c
  * @brief          : TIM6 1s software clock, TIM7 1ms scheduler (Lab04)
  *                   APB1 timer clock = 84 MHz.
  ******************************************************************************
  */
/* USER CODE END Header */

#include "tim.h"

TIM_HandleTypeDef htim6;
TIM_HandleTypeDef htim7;

volatile uint8_t  g_secTick = 0;
volatile uint16_t g_msTick = 0;

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        __HAL_RCC_TIM6_CLK_ENABLE();
        HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 6, 0);
        HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    }
    else if (htim->Instance == TIM7)
    {
        __HAL_RCC_TIM7_CLK_ENABLE();
        HAL_NVIC_SetPriority(TIM7_IRQn, 7, 0);
        HAL_NVIC_EnableIRQ(TIM7_IRQn);
    }
}

void MX_TIM6_Init(void)
{
    TIM_ClockConfigTypeDef clk;
    TIM_MasterConfigTypeDef mst;

    htim6.Instance = TIM6;
    htim6.Init.Prescaler = 8400U - 1U;      /* 84 MHz / 8400 = 10 kHz */
    htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim6.Init.Period = 10000U - 1U;        /* 10 kHz / 10000 = 1 Hz */
    htim6.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim6) != HAL_OK)
    {
        Error_Handler();
    }

    clk.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_TIM_ConfigClockSource(&htim6, &clk) != HAL_OK)
    {
        Error_Handler();
    }

    mst.MasterOutputTrigger = TIM_TRGO_RESET;
    mst.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &mst) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_TIM_Base_Start_IT(&htim6);
}

void MX_TIM7_Init(void)
{
    TIM_ClockConfigTypeDef clk;
    TIM_MasterConfigTypeDef mst;

    htim7.Instance = TIM7;
    htim7.Init.Prescaler = 84U - 1U;        /* 84 MHz / 84 = 1 MHz */
    htim7.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim7.Init.Period = 1000U - 1U;         /* 1 MHz / 1000 = 1 kHz */
    htim7.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim7.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim7) != HAL_OK)
    {
        Error_Handler();
    }

    clk.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_TIM_ConfigClockSource(&htim7, &clk) != HAL_OK)
    {
        Error_Handler();
    }

    mst.MasterOutputTrigger = TIM_TRGO_RESET;
    mst.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim7, &mst) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_TIM_Base_Start_IT(&htim7);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        g_secTick = 1;
    }
    else if (htim->Instance == TIM7)
    {
        g_msTick++;
    }
}
