/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : lcd.c
  * @brief          : FSMC 8080 320x240 LCD driver (Lab04) - auto probe build
  *
  * Auto-probe build: cycles through 4 FSMC chip-select / RS-line combinations,
  * painting a distinct solid colour with each.  Report the clean colour you see:
  *   RED    = NE3 + A16   (0x68000000 / 0x68020000)
  *   GREEN  = NE1 + A16   (0x60000000 / 0x60020000)
  *   BLUE   = NE4 + A16   (0x6C000000 / 0x6C200000)
  *   YELLOW = NE3 + A0    (0x68000000 / 0x68000002)
  ******************************************************************************
  */
/* USER CODE END Header */

#include "lcd.h"
#include "font.h"
#include "stm32f4xx_ll_fsmc.h"

/* ---------------- FSMC bank bases ---------------- */
#define FSMC_BK1  0x60000000U
#define FSMC_BK3  0x68000000U
#define FSMC_BK4  0x6C000000U

/* RS (command/data select) address offsets, 16-bit bus */
#define RS_A16    0x00020000U
#define RS_A0     0x00000002U

/* Active command/data addresses - changed by LCD_Probe() */
static volatile uint16_t *s_lcd_cmd  = (volatile uint16_t *)FSMC_BK3;
static volatile uint16_t *s_lcd_data = (volatile uint16_t *)(FSMC_BK3 + RS_A16);

#define LCD_CMD_ADDR   (*s_lcd_cmd)
#define LCD_DATA_ADDR  (*s_lcd_data)

/* LCD control pins */
#define LCD_RST_GPIO     GPIOC
#define LCD_RST_PIN      GPIO_PIN_6
#define LCD_BLK_GPIO     GPIOC
#define LCD_BLK_PIN      GPIO_PIN_7

static void LCD_WriteCmd(uint16_t cmd)
{
    LCD_CMD_ADDR = cmd;
}

static void LCD_WriteData(uint16_t data)
{
    LCD_DATA_ADDR = data;
}

static void LCD_WriteCmdData(uint8_t cmd, const uint8_t *data, uint8_t len)
{
    uint8_t i;
    LCD_WriteCmd(cmd);
    for (i = 0; i < len; i++)
    {
        LCD_WriteData(data[i]);
    }
}

/* ---------------- FSMC GPIO (all NE pins + A16 + A0) ---------------- */
static void FSMC_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio;

    __HAL_RCC_FSMC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_FSMC;

    /* PD0,PD1 = D2,D3; PD4=NOE; PD5=NWE; PD7=NE1; PD8..10=D13..D15;
       PD11=A16; PD14,PD15=D0,D1 */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_7 |
               GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11 |
               GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* PE7..PE15 = FSMC D4..D12 */
    gpio.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
               GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOE, &gpio);

    /* NOTE: PF0 is LED1 on this board (GPIOF ODR bit0), do NOT use as FSMC_A0 */
    /* PG9=NE2, PG10=NE3, PG12=NE4 */
    gpio.Pin = GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_12;
    HAL_GPIO_Init(GPIOG, &gpio);
}

/* ---------------- FSMC bank configuration ---------------- */
static void FSMC_ConfigBank(uint32_t bank)
{
    FSMC_NORSRAM_TimingTypeDef timing;
    FSMC_NORSRAM_InitTypeDef init;

    /* Relaxed timing for 168MHz HCLK - original 2/6 was too fast (bus fault) */
    timing.AddressSetupTime = 15;
    timing.AddressHoldTime = 15;
    timing.DataSetupTime = 60;
    timing.BusTurnAroundDuration = 15;
    timing.CLKDivision = 2;
    timing.DataLatency = 0;
    timing.AccessMode = FSMC_ACCESS_MODE_A;

    init.NSBank = bank;
    init.DataAddressMux = FSMC_DATA_ADDRESS_MUX_DISABLE;
    init.MemoryType = FSMC_MEMORY_TYPE_SRAM;
    init.MemoryDataWidth = FSMC_NORSRAM_MEM_BUS_WIDTH_16;
    init.BurstAccessMode = FSMC_BURST_ACCESS_MODE_DISABLE;
    init.WaitSignalPolarity = FSMC_WAIT_SIGNAL_POLARITY_LOW;
    init.WrapMode = FSMC_WRAP_MODE_DISABLE;
    init.WaitSignalActive = FSMC_WAIT_TIMING_BEFORE_WS;
    init.WriteOperation = FSMC_WRITE_OPERATION_ENABLE;
    init.WaitSignal = FSMC_WAIT_SIGNAL_DISABLE;
    init.ExtendedMode = FSMC_EXTENDED_MODE_DISABLE;
    init.AsynchronousWait = FSMC_ASYNCHRONOUS_WAIT_DISABLE;
    init.WriteBurst = FSMC_WRITE_BURST_DISABLE;
    init.ContinuousClock = FSMC_CONTINUOUS_CLOCK_SYNC_ONLY;
    init.WriteFifo = 0;  /* F407 has no write FIFO */
    init.PageSize = FSMC_PAGE_SIZE_NONE;

    FSMC_NORSRAM_Init(FSMC_NORSRAM_DEVICE, &init);
    FSMC_NORSRAM_Timing_Init(FSMC_NORSRAM_DEVICE, &timing, bank);
    /* LL FSMC_NORSRAM_Init configures BCR but does NOT set MBKEN.
       Must enable the bank explicitly, otherwise any access bus-faults. */
    __FSMC_NORSRAM_ENABLE(FSMC_NORSRAM_DEVICE, bank);
}

/* ---------------- LCD reset / init sequence ---------------- */
static void LCD_Reset(void)
{
    HAL_GPIO_WritePin(LCD_RST_GPIO, LCD_RST_PIN, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(LCD_RST_GPIO, LCD_RST_PIN, GPIO_PIN_SET);
    HAL_Delay(120);
}

static void LCD_SendInitSeq(void)
{
    static const uint8_t cmd_cf[]  = {0x00, 0xC1, 0x30};
    static const uint8_t cmd_ed[]  = {0x64, 0x03, 0x12, 0x81};
    static const uint8_t cmd_e8[]  = {0x85, 0x00, 0x78};
    static const uint8_t cmd_cb[]  = {0x39, 0x2C, 0x00, 0x34, 0x02};
    static const uint8_t cmd_f7[]  = {0x20};
    static const uint8_t cmd_ea[]  = {0x00, 0x00};
    static const uint8_t cmd_c0[]  = {0x1B};
    static const uint8_t cmd_c1[]  = {0x12};
    static const uint8_t cmd_c5[]  = {0x32, 0x3C};
    static const uint8_t cmd_c7[]  = {0x9B};
    static const uint8_t cmd_36[]  = {0x28}; /* landscape 320x240, BGR */
    static const uint8_t cmd_3a[]  = {0x55}; /* RGB565 */
    static const uint8_t cmd_b1[]  = {0x00, 0x18};
    static const uint8_t cmd_f2[]  = {0x08};
    static const uint8_t cmd_e0[]  = {0x1F,0x1A,0x18,0x0A,0x0F,0x06,0x45,0x47,
                                      0x09,0x0A,0x0A,0x17,0x37,0x33,0x6F,0x37};
    static const uint8_t cmd_e1[]  = {0x1F,0x1B,0x18,0x0B,0x0F,0x07,0x3E,0x4C,
                                      0x0C,0x0D,0x0D,0x1A,0x27,0x2F,0x64,0x4F};

    LCD_WriteCmdData(0xCF, cmd_cf, sizeof(cmd_cf));
    LCD_WriteCmdData(0xED, cmd_ed, sizeof(cmd_ed));
    LCD_WriteCmdData(0xE8, cmd_e8, sizeof(cmd_e8));
    LCD_WriteCmdData(0xCB, cmd_cb, sizeof(cmd_cb));
    LCD_WriteCmdData(0xF7, cmd_f7, sizeof(cmd_f7));
    LCD_WriteCmdData(0xEA, cmd_ea, sizeof(cmd_ea));
    LCD_WriteCmdData(0xC0, cmd_c0, sizeof(cmd_c0));
    LCD_WriteCmdData(0xC1, cmd_c1, sizeof(cmd_c1));
    LCD_WriteCmdData(0xC5, cmd_c5, sizeof(cmd_c5));
    LCD_WriteCmdData(0xC7, cmd_c7, sizeof(cmd_c7));
    LCD_WriteCmdData(0x36, cmd_36, sizeof(cmd_36));
    LCD_WriteCmdData(0x3A, cmd_3a, sizeof(cmd_3a));
    LCD_WriteCmdData(0xB1, cmd_b1, sizeof(cmd_b1));
    LCD_WriteCmdData(0xF2, cmd_f2, sizeof(cmd_f2));
    LCD_WriteCmdData(0xE0, cmd_e0, sizeof(cmd_e0));
    LCD_WriteCmdData(0xE1, cmd_e1, sizeof(cmd_e1));

    LCD_WriteCmd(0x11);
    HAL_Delay(120);
    LCD_WriteCmd(0x29);
    HAL_Delay(20);
}

/* ---------------- Public init: auto-probe ---------------- */
void LCD_Init(void)
{
    GPIO_InitTypeDef gpio;

    /* RST / backlight GPIO */
    __HAL_RCC_GPIOC_CLK_ENABLE();
    gpio.Pin = LCD_RST_PIN | LCD_BLK_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
    HAL_GPIO_WritePin(LCD_BLK_GPIO, LCD_BLK_PIN, GPIO_PIN_SET);

    FSMC_GPIO_Init();

    /* Single fixed config: NE3 + A16 (board silkscreen FSMC_NE3).
       Multi-bank probing caused IMPRECISERR bus faults - removed. */
    s_lcd_cmd  = (volatile uint16_t *)FSMC_BK3;
    s_lcd_data = (volatile uint16_t *)(FSMC_BK3 + RS_A16);
    FSMC_ConfigBank(FSMC_NORSRAM_BANK3);
    LCD_Reset();
    LCD_SendInitSeq();
    LCD_Clear(LCD_COLOR_RED);   /* diagnostic: solid red = init OK */
}

/* ---------------- Drawing primitives ---------------- */
static void LCD_SetWindow(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    LCD_WriteCmd(0x2A);
    LCD_WriteData((uint16_t)(x >> 8));
    LCD_WriteData((uint16_t)(x & 0xFF));
    LCD_WriteData((uint16_t)((x + w - 1) >> 8));
    LCD_WriteData((uint16_t)((x + w - 1) & 0xFF));

    LCD_WriteCmd(0x2B);
    LCD_WriteData((uint16_t)(y >> 8));
    LCD_WriteData((uint16_t)(y & 0xFF));
    LCD_WriteData((uint16_t)((y + h - 1) >> 8));
    LCD_WriteData((uint16_t)((y + h - 1) & 0xFF));

    LCD_WriteCmd(0x2C);
}

void LCD_DrawPixel(uint16_t x, uint16_t y, uint16_t color)
{
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
    LCD_SetWindow(x, y, 1, 1);
    LCD_DATA_ADDR = color;
}

void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t i, total;
    if (w == 0 || h == 0) return;
    if (x >= LCD_WIDTH) return;
    if (y >= LCD_HEIGHT) return;
    if ((uint32_t)x + w > LCD_WIDTH)  w = LCD_WIDTH - x;
    if ((uint32_t)y + h > LCD_HEIGHT) h = LCD_HEIGHT - y;

    LCD_SetWindow(x, y, w, h);
    total = (uint32_t)w * h;
    for (i = 0; i < total; i++)
    {
        LCD_DATA_ADDR = color;
    }
}

void LCD_Clear(uint16_t color)
{
    LCD_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, color);
}

/* ---------------- UTF-8 decode ---------------- */
static uint16_t UTF8_Next(const char **p)
{
    const uint8_t *s = (const uint8_t *)*p;
    uint16_t code;

    if (s[0] < 0x80)
    {
        *p = (const char *)(s + 1);
        return s[0];
    }
    if ((s[0] & 0xE0) == 0xC0)
    {
        code = (uint16_t)(((s[0] & 0x1F) << 6) | (s[1] & 0x3F));
        *p = (const char *)(s + 2);
        return code;
    }
    if ((s[0] & 0xF0) == 0xE0)
    {
        code = (uint16_t)(((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F));
        *p = (const char *)(s + 3);
        return code;
    }
    *p = (const char *)(s + 1);
    return 0;
}

static uint8_t GlyphWidth(uint16_t code, uint8_t size)
{
    if (code >= 0x20 && code <= 0x7E)
    {
        if (size == 16) return FONT_ASCII_W_16;
        if (size == 24) return FONT_ASCII_W_24;
        return FONT_ASCII_W_32;
    }
    if (size == 16) return FONT_CN_W_16;
    return FONT_CN_W_24;
}

static uint8_t GlyphHeight(uint8_t size)
{
    if (size == 16) return FONT_CN_H_16;
    if (size == 24) return FONT_CN_H_24;
    return FONT_ASCII_H_32;
}

/* Row bytes for the packed glyph bitmap */
static uint8_t GlyphRowBytes(uint16_t code, uint8_t size)
{
    if (code >= 0x20 && code <= 0x7E)
    {
        if (size == 16) return FONT_ASCII_RB_16;
        if (size == 24) return FONT_ASCII_RB_24;
        return FONT_ASCII_RB_32;
    }
    if (size == 16) return FONT_CN_RB_16;
    return FONT_CN_RB_24;
}

uint16_t LCD_TextWidth(const char *str, uint8_t size)
{
    uint16_t width = 0;
    if (!str) return 0;
    while (*str)
    {
        width += GlyphWidth(UTF8_Next(&str), size);
    }
    return width;
}

void LCD_DrawText(uint16_t x, uint16_t y, const char *str, uint8_t size,
                  uint16_t fg, uint16_t bg)
{
    uint16_t cx = x;

    if (!str) return;
    while (*str)
    {
        uint16_t code = UTF8_Next(&str);
        const uint8_t *bits;
        uint8_t w, h, rb, row, col;

        if (code >= 0x20 && code <= 0x7E)
        {
            bits = Font_GetAscii((uint8_t)code, size);
            w = GlyphWidth(code, size);
            h = GlyphHeight(size);
            rb = GlyphRowBytes(code, size);
        }
        else
        {
            uint8_t cn_size = (size == 32) ? 24 : size;
            bits = Font_GetCn(code, cn_size);
            w = GlyphWidth(code, cn_size);
            h = GlyphHeight(cn_size);
            rb = GlyphRowBytes(code, cn_size);
        }

        if (bits)
        {
            LCD_SetWindow(cx, y, w, h);
            for (row = 0; row < h; row++)
            {
                const uint8_t *rowBits = &bits[(uint16_t)row * rb];
                for (col = 0; col < w; col++)
                {
                    uint8_t byte = rowBits[col >> 3];
                    uint8_t mask = (uint8_t)(0x80U >> (col & 7U));
                    LCD_DATA_ADDR = (byte & mask) ? fg : bg;
                }
            }
        }
        cx = (uint16_t)(cx + w);
    }
}

void LCD_DrawTextCentered(uint16_t x, uint16_t y, uint16_t box_w,
                          const char *str, uint8_t size,
                          uint16_t fg, uint16_t bg)
{
    uint16_t tw = LCD_TextWidth(str, size);
    uint16_t sx = (tw < box_w) ? (uint16_t)(x + (box_w - tw) / 2) : x;
    LCD_DrawText(sx, y, str, size, fg, bg);
}
