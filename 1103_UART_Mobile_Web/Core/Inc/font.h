/* Auto-generated bitmap font for Lab04 LCD UI. Do not edit by hand. */
#ifndef __FONT_H
#define __FONT_H
#include "main.h"

#define FONT_ASCII_W_16      8
#define FONT_ASCII_H_16     16
#define FONT_ASCII_RB_16     1
#define FONT_ASCII_W_24     16
#define FONT_ASCII_H_24     24
#define FONT_ASCII_RB_24     2
#define FONT_ASCII_W_32     16
#define FONT_ASCII_H_32     32
#define FONT_ASCII_RB_32     2
#define FONT_CN_W_16       16
#define FONT_CN_H_16       16
#define FONT_CN_RB_16       2
#define FONT_CN_W_24       24
#define FONT_CN_H_24       24
#define FONT_CN_RB_24       3

extern const uint8_t g_font_ascii_16[];
extern const uint8_t g_font_ascii_24[];
extern const uint8_t g_font_ascii_32[];
extern const uint8_t g_font_cn_16[];
extern const uint8_t g_font_cn_24[];
extern const uint16_t g_font_cn_codes_16[];
extern const uint16_t g_font_cn_codes_24[];
extern const uint16_t g_font_cn_count_16;
extern const uint16_t g_font_cn_count_24;

const uint8_t *Font_GetAscii(uint8_t c, uint8_t size);
const uint8_t *Font_GetCn(uint16_t code, uint8_t size);

#endif /* __FONT_H */
