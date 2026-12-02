/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : usart.h
  * @brief          : USART1 115200 8N1 interrupt queue + text telemetry (Lab07)
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __USART_H
#define __USART_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define UART_RX_QUEUE_SIZE  64U

extern UART_HandleTypeDef huart1;

void MX_USART1_UART_Init(void);
void UART_StartReceive(void);
uint8_t UART_QueuePop(uint8_t *byte);
void UART_SendByte(uint8_t byte);
void UART_SendLine(const char *text);
void UART_AckLine(void);
uint8_t UART_GetAck(void);

/* Called by HAL_UART_RxCpltCallback. */
void App_RxIRQ(uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* __USART_H */
