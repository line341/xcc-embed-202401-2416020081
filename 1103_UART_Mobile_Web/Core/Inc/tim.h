/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : tim.h
  * @brief          : TIM6 1s software clock, TIM7 1ms scheduler (Lab04)
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __TIM_H
#define __TIM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

extern TIM_HandleTypeDef htim6;
extern TIM_HandleTypeDef htim7;
extern volatile uint8_t  g_secTick;
extern volatile uint16_t g_msTick;

void MX_TIM6_Init(void);
void MX_TIM7_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* __TIM_H */
