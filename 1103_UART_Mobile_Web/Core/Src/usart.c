/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : usart.c
  * @brief          : USART1 115200 8N1 interrupt queue + text telemetry (Lab07)
  *
  *  Downlink is still 7 raw bytes. Uplink is text lines terminated by LF:
  *  Hello World / ENV / ERR / ACK / TIME. The ACK is no longer a raw counter
  *  byte, because that conflicts with LF-based line framing on the host.
  ******************************************************************************
  */
/* USER CODE END Header */

#include "usart.h"
#include <stdio.h>
#include <string.h>

UART_HandleTypeDef huart1;

static volatile uint8_t s_rxQueue[UART_RX_QUEUE_SIZE];
static volatile uint16_t s_head = 0;
static volatile uint16_t s_tail = 0;
static volatile uint8_t s_rxByte = 0;
static volatile uint8_t s_ack = 0;

void HAL_UART_MspInit(UART_HandleTypeDef *uartHandle)
{
    GPIO_InitTypeDef gpio;

    if (uartHandle->Instance == USART1)
    {
        __HAL_RCC_USART1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        /* PA9 = TX, PA10 = RX */
        gpio.Pin = GPIO_PIN_9 | GPIO_PIN_10;
        gpio.Mode = GPIO_MODE_AF_PP;
        gpio.Pull = GPIO_NOPULL;
        gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        gpio.Alternate = GPIO_AF7_USART1;
        HAL_GPIO_Init(GPIOA, &gpio);

        HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
        HAL_NVIC_EnableIRQ(USART1_IRQn);
    }
}

void MX_USART1_UART_Init(void)
{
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
}

void UART_StartReceive(void)
{
    HAL_UART_Receive_IT(&huart1, (uint8_t *)&s_rxByte, 1);
}

void App_RxIRQ(uint8_t byte)
{
    uint16_t next = (uint16_t)((s_head + 1U) % UART_RX_QUEUE_SIZE);
    if (next != s_tail)
    {
        s_rxQueue[s_head] = byte;
        s_head = next;
    }
}

uint8_t UART_QueuePop(uint8_t *byte)
{
    if (s_tail == s_head)
    {
        return 0;
    }
    *byte = s_rxQueue[s_tail];
    s_tail = (uint16_t)((s_tail + 1U) % UART_RX_QUEUE_SIZE);
    return 1;
}

void UART_SendByte(uint8_t byte)
{
    HAL_UART_Transmit(&huart1, &byte, 1U, 100U);
}

/* Send one LF-terminated text line. */
void UART_SendLine(const char *text)
{
    size_t len;

    if (!text) return;
    len = strlen(text);
    if (len == 0U) return;
    HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)len, 100U);
    if (text[len - 1U] != '\n')
    {
        HAL_UART_Transmit(&huart1, (uint8_t *)"\n", 1U, 100U);
    }
}

/* One cumulative ACK per received byte, in text form (ACK,<n>\n). */
void UART_AckLine(void)
{
    char buf[16];
    int n = snprintf(buf, sizeof(buf), "ACK,%u\n", (unsigned)s_ack);

    if (n > 0)
    {
        HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)n, 100U);
    }
    s_ack = (uint8_t)(s_ack + 1U);
}

uint8_t UART_GetAck(void)
{
    return s_ack;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        App_RxIRQ((uint8_t)s_rxByte);
        UART_StartReceive();
    }
}
