/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : dht11.h
  * @brief          : DHT11 on PC13, EXTI edge capture + DWT pulse width (Lab04)
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __DHT11_H
#define __DHT11_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

typedef struct
{
    uint8_t  hum_int;
    uint8_t  hum_dec;
    int8_t   temp_int;
    uint8_t  temp_dec;
    uint8_t  valid;
} DHT11_Data;

void DHT11_Init(void);
void DHT11_Start(void);
void DHT11_Cancel(void);
uint8_t DHT11_IsReady(void);
DHT11_Data DHT11_GetData(void);
void DHT11_EXTI_Callback(void);

#ifdef __cplusplus
}
#endif

#endif /* __DHT11_H */
