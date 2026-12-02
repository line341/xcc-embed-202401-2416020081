/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : lcd.h
  * @brief          : FSMC 8080 ILI9341 320x240 LCD driver (Lab04)
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __LCD_H
#define __LCD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* RGB565 colours */
#define LCD_COLOR_BLACK    0x0000U
#define LCD_COLOR_WHITE    0xFFFFU
#define LCD_COLOR_RED      0xF800U
#define LCD_COLOR_GREEN    0x07E0U
#define LCD_COLOR_BLUE     0x001FU
#define LCD_COLOR_NAVY     0x0010U
#define LCD_COLOR_YELLOW   0xFFE0U
#define LCD_COLOR_CYAN     0x07FFU
#define LCD_COLOR_GRAY     0x8410U

#define LCD_WIDTH   320U
#define LCD_HEIGHT  240U

void LCD_Init(void);
void LCD_Clear(uint16_t color);
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void LCD_DrawPixel(uint16_t x, uint16_t y, uint16_t color);

/* Text: str is UTF-8 encoded C string (mixed ASCII + Chinese). */
uint16_t LCD_TextWidth(const char *str, uint8_t size);
void LCD_DrawText(uint16_t x, uint16_t y, const char *str, uint8_t size,
                  uint16_t fg, uint16_t bg);
void LCD_DrawTextCentered(uint16_t x, uint16_t y, uint16_t box_w,
                          const char *str, uint8_t size,
                          uint16_t fg, uint16_t bg);

#ifdef __cplusplus
}
#endif

#endif /* __LCD_H */
