#include "lcd.h"

#define LCD_MMIO(addr)     (*(volatile uint32_t *)(uintptr_t)(addr))
#define LCD_GPIO_DIR      LCD_MMIO(0x10100000u)
#define LCD_GPIO_OUT      LCD_MMIO(0x10100008u)
#define LCD_GPIO_FUNC     LCD_MMIO(0x1010001Cu)
#define LCD_GPIO_MUX      LCD_MMIO(0x10100020u)

#define LCD_SPI_BASE      0x10200000u
#define LCD_SPI_STATUS    LCD_MMIO(LCD_SPI_BASE + 0x00u)
#define LCD_SPI_CLKDIV    LCD_MMIO(LCD_SPI_BASE + 0x04u)
#define LCD_SPI_LEN       LCD_MMIO(LCD_SPI_BASE + 0x10u)
#define LCD_SPI_DUM       LCD_MMIO(LCD_SPI_BASE + 0x14u)
#define LCD_SPI_TXFIFO    LCD_MMIO(LCD_SPI_BASE + 0x18u)
#define LCD_SPI_INTCFG    LCD_MMIO(LCD_SPI_BASE + 0x24u)

#define LCD_DC_MASK       (1u << 29)
#define LCD_RST_MASK      (1u << 30)
#define LCD_BL_MASK       (1u << 31)
#define LCD_CONTROL_MASK  (LCD_DC_MASK | LCD_RST_MASK | LCD_BL_MASK)
#define LCD_QSPI_MASK     0x0101F000u
#define LCD_X_OFFSET      2u
#define LCD_Y_OFFSET      3u
#define LCD_SPI_START     0x102u
#define LCD_SPI_IDLE      1u
#define LCD_SPI_TIMEOUT   100000u
#define LCD_MTIME         LCD_MMIO(0x02000000u)

#ifndef LCD_SPI_DIV
#define LCD_SPI_DIV       3u
#endif

// SDK disagrees on FIFO depth (10 vs 32 words). Start with 8.
// Do not increase until verified with nonuniform pixel data on silicon.
#ifndef LCD_BURST_WORDS
#define LCD_BURST_WORDS   8u
#endif

#if LCD_BURST_WORDS < 1 || LCD_BURST_WORDS > 32
#error "LCD_BURST_WORDS must be 1..32 and must not exceed the verified FIFO depth"
#endif

#define LCD_INLINE static inline __attribute__((always_inline))

/******************************* Low-level QSPI *******************************/
// 5-instruction timed poll; a timeout aborts the current operation.
LCD_INLINE bool lcd_spi_wait(void) {
    uint32_t status, left = LCD_SPI_TIMEOUT;
    __asm__ volatile(
        ".balign 8\n\t"
        "1: lw %[status], 0(%[base])\n\t"
        "andi %[status], %[status], 127\n\t"
        "beq %[status], %[idle], 2f\n\t"
        "addi %[left], %[left], -1\n\t"
        "bnez %[left], 1b\n\t"
        "2:\n\t"
        : [status] "=&r"(status), [left] "+&r"(left)
        : [base] "r"(LCD_SPI_BASE), [idle] "r"(LCD_SPI_IDLE)
        : "memory"
    );
    return status == LCD_SPI_IDLE;
}

// All FIFO words are MSB-first; LEN[31:16] is the number of data bits.
LCD_INLINE bool lcd_spi_start(uint32_t bits) {
    LCD_SPI_LEN = bits << 16;
    LCD_SPI_STATUS = LCD_SPI_START;
    return lcd_spi_wait();
}

LCD_INLINE bool lcd_spi_word(uint32_t data, uint32_t bits) {
    LCD_SPI_TXFIFO = data;
    return lcd_spi_start(bits);
}

// Preconditions: words > 0, FIFO empty, words <= verified FIFO depth.
LCD_INLINE void lcd_fifo_repeat(uint32_t data, uint32_t words) {
    __asm__ volatile(
        ".balign 8\n\t"
        "1: sw %[data], 24(%[base])\n\t"
        "addi %[words], %[words], -1\n\t"
        "bnez %[words], 1b\n\t"
        : [words] "+&r"(words)
        : [data] "r"(data), [base] "r"(LCD_SPI_BASE)
        : "memory"
    );
}

LCD_INLINE void lcd_fifo_copy(const uint32_t *src, uint32_t words) {
    const uint32_t *end = src + words;
    uint32_t data;
    __asm__ volatile(
        ".balign 8\n\t"
        "1: lw %[data], 0(%[src])\n\t"
        "sw %[data], 24(%[base])\n\t"
        "addi %[src], %[src], 4\n\t"
        "bne %[src], %[end], 1b\n\t"
        : [src] "+&r"(src), [data] "=&r"(data)
        : [end] "r"(end), [base] "r"(LCD_SPI_BASE)
        : "memory"
    );
}

/******************************* ST7735 window *******************************/
LCD_INLINE bool lcd_rect_valid(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    return x < LCD_WIDTH && y < LCD_HEIGHT && width && height && width <= LCD_WIDTH - x && height <= LCD_HEIGHT - y;
}

// Snapshot GPIO once; exclusive access to GPIO0 is required during the transaction.
// Leave D/C high after RAMWR. Never change D/C before the preceding transfer completes.
bool lcd_window(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    uint32_t low = LCD_GPIO_OUT & ~LCD_DC_MASK, high = low | LCD_DC_MASK;
    x += LCD_X_OFFSET;
    y += LCD_Y_OFFSET;
    uint32_t cols = (x << 16) | (x + width - 1u), rows = (y << 16) | (y + height - 1u);

    LCD_GPIO_OUT = low;
    if (!lcd_spi_word(0x2Au << 24, 8u)) return false;
    LCD_GPIO_OUT = high;
    if (!lcd_spi_word(cols, 32u)) return false;
    LCD_GPIO_OUT = low;
    if (!lcd_spi_word(0x2Bu << 24, 8u)) return false;
    LCD_GPIO_OUT = high;
    if (!lcd_spi_word(rows, 32u)) return false;
    LCD_GPIO_OUT = low;
    if (!lcd_spi_word(0x2Cu << 24, 8u)) return false;
    LCD_GPIO_OUT = high;
    return true;
}

// RV32E has no MUL. At most 8 iterations; avoid depending on libgcc.
LCD_INLINE uint32_t lcd_pixel_count(uint32_t width, uint32_t height) {
    if (__builtin_constant_p(width) && __builtin_constant_p(height)) return width * height;
    uint32_t count = 0;
    do {
        if (height & 1u) count += width;
        width <<= 1;
        height >>= 1;
    } while (height);
    return count;
}

/******************************* Pixel transfer *******************************/
// Fill the entire rectangle as one logical pixel stream, not row by row.
static bool lcd_repeat_pixels(uint32_t pixels, uint16_t color) { // 用纯色清屏
    uint32_t data = LCD_PACK(color, color);
    while (pixels >= LCD_BURST_WORDS * 2u) {
        lcd_fifo_repeat(data, LCD_BURST_WORDS);
        if (!lcd_spi_start(LCD_BURST_WORDS * 32u)) return false;
        pixels -= LCD_BURST_WORDS * 2u;
    }
    if (!pixels) return true;
    // An odd final pixel uses the high half of the final FIFO word.
    lcd_fifo_repeat(data, (pixels + 1u) >> 1);
    return lcd_spi_start(pixels << 4);
}

static bool lcd_copy_pixels(uint32_t pixels, const uint32_t *src) { // 用src图片填充
    while (pixels >= LCD_BURST_WORDS * 2u) {
        lcd_fifo_copy(src, LCD_BURST_WORDS);
        if (!lcd_spi_start(LCD_BURST_WORDS * 32u)) return false;
        src += LCD_BURST_WORDS;
        pixels -= LCD_BURST_WORDS * 2u;
    }
    if (!pixels) return true;
    lcd_fifo_copy(src, (pixels + 1u) >> 1);
    return lcd_spi_start(pixels << 4);
}

/******************************* Initialization *******************************/
// Only used during initialization; mtime increments at 25 MHz.
static void lcd_delay_ticks(uint32_t ticks) {
    uint32_t target = LCD_MTIME + ticks;
    while ((int32_t)(LCD_MTIME - target) < 0);
}

// Initialization commands: 1..16 bytes, prepacked MSB-first.
typedef struct {
    uint8_t cmd, bytes;
    uint32_t data[4];
} lcd_init_cmd_t;

static const lcd_init_cmd_t lcd_init_seq[] = {
    {0xB1, 3, {0x012C2D00u}},
    {0xB2, 3, {0x012C2D00u}},
    {0xB3, 6, {0x012C2D01u, 0x2C2D0000u}},
    {0xB4, 1, {0x07000000u}},
    {0xC0, 3, {0xA2028400u}},
    {0xC1, 1, {0xC5000000u}},
    {0xC2, 2, {0x0A000000u}},
    {0xC3, 2, {0x8A2A0000u}},
    {0xC4, 2, {0x8AEE0000u}},
    {0xC5, 1, {0x0E000000u}},
    {0x36, 1, {0xC8000000u}},
    {0xE0, 16, {0x0F1A0F18u, 0x2F282220u, 0x1F1B2337u, 0x00070210u}},
    {0xE1, 16, {0x0F1B0F17u, 0x332C292Eu, 0x30393F3Cu, 0x00071F10u}},
    {0xF0, 1, {0x01000000u}},
    {0xF6, 1, {0x00000000u}},
    {0x3A, 1, {0x05000000u}},
    {0x29, 0, {0u}}
};

bool lcd_init(void) {
    // Configure control GPIOs and QSPI ALT0 without disturbing other pins.
    LCD_GPIO_OUT &= ~LCD_CONTROL_MASK;
    LCD_GPIO_DIR |= LCD_CONTROL_MASK;
    LCD_GPIO_MUX &= ~LCD_QSPI_MASK;
    LCD_GPIO_FUNC = (LCD_GPIO_FUNC & ~LCD_CONTROL_MASK) | LCD_QSPI_MASK;

    LCD_SPI_STATUS = 0x10u;
    LCD_SPI_STATUS = 0u;
    LCD_SPI_INTCFG = 0u;
    LCD_SPI_DUM = 0u;
    LCD_SPI_CLKDIV = LCD_SPI_DIV;
    if (!lcd_spi_wait()) return false;

    lcd_delay_ticks(250000u);    // RST low for 10 ms.
    LCD_GPIO_OUT |= LCD_RST_MASK;
    lcd_delay_ticks(3000000u);  // 120 ms after reset.
    if (!lcd_spi_word(0x11u << 24, 8u)) return false;  // SLPOUT.
    lcd_delay_ticks(3000000u);  // 120 ms after sleep out.

    uint32_t low = LCD_GPIO_OUT & ~LCD_DC_MASK, high = low | LCD_DC_MASK;
    for (uint32_t i = 0; i < sizeof(lcd_init_seq) / sizeof(lcd_init_seq[0]); ++i) {
        const lcd_init_cmd_t *cmd = &lcd_init_seq[i];
        LCD_GPIO_OUT = low;
        if (!lcd_spi_word((uint32_t)cmd->cmd << 24, 8u)) return false;
        if (cmd->bytes) {
            LCD_GPIO_OUT = high;
            uint32_t bytes = cmd->bytes;
            const uint32_t *src = cmd->data;
            while (bytes) {
                uint32_t chunk = bytes > LCD_BURST_WORDS * 4u ? LCD_BURST_WORDS * 4u : bytes;
                uint32_t words = (chunk + 3u) >> 2;
                lcd_fifo_copy(src, words);
                if (!lcd_spi_start(chunk << 3)) return false;
                src += words;
                bytes -= chunk;
            }
        }
    }

    // Avoid displaying uninitialized GRAM when enabling the backlight.
    if (!lcd_clear(LCD_BLACK)) return false;
    LCD_GPIO_OUT |= LCD_BL_MASK;
    return true;
}

/******************************* Public drawing API *******************************/
bool lcd_clear(uint16_t color) {
    return lcd_window(0u, 0u, LCD_WIDTH, LCD_HEIGHT) && lcd_repeat_pixels(LCD_WIDTH * LCD_HEIGHT, color);
}

bool lcd_draw_pixel(uint32_t x, uint32_t y, uint16_t color) {
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) 
        return false;
    return lcd_window(x, y, 1u, 1u) && lcd_spi_word((uint32_t)color << 16, 16u);
}

bool lcd_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint16_t color) {
    if (!lcd_rect_valid(x, y, width, height)) 
        return false;
    return lcd_window(x, y, width, height) && lcd_repeat_pixels(lcd_pixel_count(width, height), color);
}

bool lcd_draw_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint32_t *packed_pixels) {
    if (!lcd_rect_valid(x, y, width, height) || !packed_pixels || ((uintptr_t)packed_pixels & 3u)) 
        return false;
    return lcd_window(x, y, width, height) && lcd_copy_pixels(lcd_pixel_count(width, height), packed_pixels);
}
