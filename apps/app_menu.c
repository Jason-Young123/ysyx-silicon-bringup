#include "lcd.h"
#include "key.h"
#include "timer.h"
#include "app.h"
#include "seg.h"
#include "ui.h"
#include "menu_icons.h"
#include "wifi.h"
#include "net.h"

/******************************* Application registry *******************************/

typedef struct {
    const char *name;
    void (*run)(void);
} MenuApp;

// Add entries here and their sources to ecos-example.yml.
// Names: A-Z, a-z, 0-9, space, '-' (max 9 chars displayed). Match menu_icons.h order.
static const MenuApp apps[] = {
    {"Snake",    snake},
    {"Tetris",   tetris},
    {"Shooter",  space_shooter},
    {"MineSweep", minesweeper},
    {"Mario",    mario},
    {"Lissajous", lissajous},
    {"Ant",      ant},
    {"Life",     conway},
    {"Music",    music},
    {"Temp/Hum", sensor},
    {"Coremark", coremark_run},
    {"WiFi Mgr", wifi_manager},
    {"Net Test", net_test},
    {"WorldInfo", world_info},
    {"Email", email_app},
};

#define MENU_COUNT    ((uint32_t)(sizeof(apps) / sizeof(apps[0])))
#define MENU_VISIBLE  4u
#define MENU_PAGES    ((MENU_COUNT + 3u) >> 2)
#define MENU_POLL_MS  5u
#define MENU_DEBOUNCE 3u
#define MENU_CARD_W   58u
#define MENU_CARD_H   40u
#define TEXT_W        120u
#define TEXT_H        10u

_Static_assert(MENU_COUNT == MENU_ICON_COUNT, "One icon per registered application");
_Static_assert(MENU_PAGES <= 9u, "Page indicator is one digit");
_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");

/******************************* LCD rendering *******************************/
// 5x7 column font, bit0 = top pixel. Sixth column is spacing.
static const uint8_t font[36][5] = {
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, // A B
    {0x3E,0x41,0x41,0x41,0x22}, {0x7F,0x41,0x41,0x22,0x1C}, // C D
    {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, // E F
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, // G H
    {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, // I J
    {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40}, // K L
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, // M N
    {0x3E,0x41,0x41,0x41,0x3E}, {0x7F,0x09,0x09,0x09,0x06}, // O P
    {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, // Q R
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, // S T
    {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, // U V
    {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63}, // W X
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, // Y Z
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, // 0 1
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, // 2 3
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, // 4 5
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, // 6 7
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, // 8 9
};
static const uint8_t lower[26][5] = {
    {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38}, // a b
    {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F}, // c d
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, // e f
    {0x08,0x54,0x54,0x54,0x3C}, {0x7F,0x08,0x04,0x04,0x78}, // g h
    {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00}, // i j
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, // k l
    {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78}, // m n
    {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08}, // o p
    {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, // q r
    {0x48,0x54,0x54,0x54,0x20}, {0x04,0x3F,0x44,0x40,0x20}, // s t
    {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, // u v
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, // w x
    {0x0C,0x50,0x50,0x50,0x3C}, {0x44,0x64,0x54,0x4C,0x44}, // y z
};
// Printable ASCII punctuation, excluding space. Preserve the original glyphs.
static const uint8_t punct[32][5] = {
    {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, // ! "
    {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, // # $
    {0x23,0x13,0x08,0x64,0x62}, {0x36,0x49,0x56,0x20,0x50}, // % &
    {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00}, // ' (
    {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, // ) *
    {0x08,0x08,0x3E,0x08,0x08}, {0x00,0x50,0x30,0x00,0x00}, // + ,
    {0x08,0x08,0x08,0x08,0x08}, {0x00,0x00,0x60,0x00,0x00}, // - .
    {0x40,0x20,0x10,0x08,0x04},                             // /
    {0x00,0x00,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00}, // : ;
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, // < =
    {0x08,0x08,0x2A,0x1C,0x08}, {0x02,0x01,0x59,0x09,0x06}, // > ?
    {0x3E,0x41,0x5D,0x55,0x1E},                             // @
    {0x00,0x7F,0x41,0x41,0x00}, {0x03,0x04,0x08,0x10,0x60}, // [ backslash
    {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04}, // ] ^
    {0x40,0x40,0x40,0x40,0x40}, {0x00,0x01,0x02,0x04,0x00}, // _ backtick
    {0x08,0x36,0x41,0x41,0x00}, {0x00,0x00,0x7F,0x00,0x00}, // { |
    {0x00,0x41,0x41,0x36,0x08}, {0x08,0x04,0x08,0x10,0x08}, // } ~
};
// Shared by text and icon transfers; one owner, synchronous LCD writes.
static uint32_t pixels[TEXT_W * TEXT_H / 2u];

static inline uint8_t glyph_col(char c, uint32_t col) {
    if ((uint8_t)c==0x82u) { static const uint8_t down[5]={0x08,0x10,0x7f,0x10,0x08}; return down[col]; }
    if (c >= 'A' && c <= 'Z') return font[(unsigned)(c - 'A')][col];
    if (c >= 'a' && c <= 'z') return lower[(unsigned)(c - 'a')][col];
    if (c >= '0' && c <= '9') return font[26u + (unsigned)(c - '0')][col];
    if (c >= '!' && c <= '/') return punct[(unsigned)(c - '!')][col];
    if (c >= ':' && c <= '@') return punct[15u + (unsigned)(c - ':')][col];
    if (c >= '[' && c <= '`') return punct[22u + (unsigned)(c - '[')][col];
    if (c >= '{' && c <= '~') return punct[28u + (unsigned)(c - '{')][col];
    return 0u;
}

// Additional glyphs used by the World Info renderer (single-byte internal codes).
uint8_t ui_glyph_col(char c, uint32_t col) {
    if (col>=5u) return 0;
    if ((uint8_t)c==0x7fu) { static const uint8_t degree[5]={0x02,0x05,0x02,0,0}; return degree[col]; }
    if ((uint8_t)c==0x80u) { static const uint8_t micro[5]={0x7c,0x20,0x20,0x20,0x3c}; return micro[col]; }
    if ((uint8_t)c==0x81u) { static const uint8_t cube[5]={0x15,0x15,0x0a,0,0}; return cube[col]; }
    return glyph_col(c,col);
}

// Four-column 7px caption alphabet; 5px advance except narrow punctuation.
uint32_t ui_caption_glyph(char c, uint32_t *width) {
    static const uint32_t caps[26]={
    0x7E09097Eu, 0x3649497Fu, 0x4141413Eu, 0x3E41417Fu,
    0x4149497Fu, 0x0109097Fu, 0x7949413Eu, 0x7F08087Fu,
    0x417F7F41u, 0x3F414020u, 0x6314087Fu, 0x4040407Fu,
    0x7F06067Fu, 0x7F18067Fu, 0x3E41413Eu, 0x0609097Fu,
    0x7E51413Eu, 0x6619097Fu, 0x31494946u, 0x017F7F01u,
    0x3F40403Fu, 0x1F60601Fu, 0x7F30307Fu, 0x631C1C63u,
    0x07787807u, 0x434D5961u
    };
    *width=4u;
    if(c>='A'&&c<='Z') return caps[(uint32_t)(c-'A')];
    if(c==' ') {*width=2u;return 0;}
    if(c=='(') {*width=2u;return 0x413eu;}
    if(c==')') {*width=2u;return 0x3e41u;}
    if(c==':') {*width=1u;return 0x24u;}
    return 0x04040404u;
}
uint32_t ui_caption_width(const char *s) {
    uint32_t n=0,w;
    while(*s) { (void)ui_caption_glyph(*s++,&w);n+=w+1u; }
    return n?n-1u:0u;
}
bool ui_caption(uint32_t x,uint32_t y,uint32_t w,const char *s,uint16_t fg,uint16_t bg) {
    uint32_t used=ui_caption_width(s);
    if(!w||w>TEXT_W||x+w>LCD_WIDTH||y+TEXT_H>LCD_HEIGHT||used>w) return false;
    for(uint32_t i=0;i<w*5u;++i) pixels[i]=LCD_PACK(bg,bg);
    uint32_t left=(w-used)>>1;
    while(*s) {
        uint32_t n,bits=ui_caption_glyph(*s++,&n);
        for(uint32_t col=0;col<n;++col) {
            uint32_t b=(bits&0xffu)<<1;bits>>=8;
            uint32_t *dst=pixels+(w-1u-left-col)*5u;
            for(uint32_t bit=0;bit<TEXT_H;bit+=2u) dst[bit>>1]=LCD_PACK((b&(1u<<bit))?fg:bg,(b&(2u<<bit))?fg:bg);
        }
        left+=n+1u;
    }
    return lcd_draw_rect(y,LCD_HEIGHT-x-w,TEXT_H,w,pixels);
}

bool ui_text(uint32_t x, uint32_t y, uint32_t w, const char *str, uint16_t fg, uint16_t bg, bool centered) {
    if (!w || w > TEXT_W || x + w > LCD_WIDTH || y + TEXT_H > LCD_HEIGHT) return false;
    uint32_t len = 0u, used = 0u;
    while (used + 6u <= w && str[len]) { ++len; used += 6u; }
    uint32_t packed = LCD_PACK(bg, bg);
    for (uint32_t i = 0; i < (w << 2) + w; ++i) pixels[i] = packed;
    uint32_t left = centered ? (w - used) >> 1 : 0u;
    uint32_t *dst = pixels + ((w - 1u - left) << 2) + (w - 1u - left);
    for (uint32_t i = 0; i < len; ++i) {
        for (uint32_t col = 0; col < 5u; ++col) {
            uint32_t bits = (uint32_t)glyph_col(str[i], col) << 1;
            for (uint32_t bit = 0; bit < TEXT_H; bit += 2u) dst[bit >> 1] = LCD_PACK((bits & (1u << bit)) ? fg : bg, (bits & (2u << bit)) ? fg : bg);
            dst -= 5;
        }
        // The last character need not advance past the start of the buffer.
        if (i + 1u < len) dst -= 5;
    }
    return lcd_draw_rect(y, LCD_HEIGHT - x - w, TEXT_H, w, pixels);
}

// Preserve the regular 5x7 glyphs in every control hint. Only spaces shrink
// if the whole line exceeds its available width.
uint32_t ui_hint_space(const char *s, uint32_t width) {
    uint32_t chars=0,spaces=0;
    for(;*s;++s) {++chars;spaces+=*s==' ';}
    if(chars*6u<=width) return 6u;
    return spaces?3u:6u;
}
bool ui_hint(uint32_t y, const char *s, uint16_t fg, uint16_t bg) {
    uint32_t space=ui_hint_space(s,TEXT_W),used=0;
    for(const char *p=s;*p;++p) used+=*p==' '?space:6u;
    if(used>TEXT_W||y+TEXT_H>LCD_HEIGHT) return false;
    if(space==6u) return ui_text(4u,y,TEXT_W,s,fg,bg,true);
    for(uint32_t i=0;i<TEXT_W*5u;++i) pixels[i]=LCD_PACK(bg,bg);
    uint32_t left=(TEXT_W-used)>>1;
    for(;*s;++s) {
        if(*s==' ') {left+=space;continue;}
        for(uint32_t col=0;col<5u;++col) {
            uint32_t b=(uint32_t)glyph_col(*s,col)<<1;
            uint32_t *dst=pixels+(TEXT_W-1u-left-col)*5u;
            for(uint32_t bit=0;bit<TEXT_H;bit+=2u) dst[bit>>1]=LCD_PACK((b&(1u<<bit))?fg:bg,(b&(2u<<bit))?fg:bg);
        }
        left+=6u;
    }
    return lcd_draw_rect(y,LCD_HEIGHT-4u-TEXT_W,TEXT_H,TEXT_W,pixels);
}

bool app_centered_text(uint32_t y, const char *str, uint16_t fg, uint16_t bg) {
    return ui_text(4u, y, TEXT_W, str, fg, bg, true);
}

// Fixed-width zero-padded numbers; at most 9 subtractions per digit.
bool ui_number(uint32_t x, uint32_t y, uint32_t digits, uint32_t value, uint16_t fg, uint16_t bg) {
    static const uint32_t powers[] = {1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u};
    if (!digits || digits > 7u) return false;
    if (value >= powers[digits]) value = powers[digits] - 1u;
    char str[8];
    for (uint32_t i = 0; i < digits; ++i) {
        uint32_t base = powers[digits - i - 1u];
        char d = '0';
        while (value >= base) { value -= base; ++d; }
        str[i] = d;
    }
    str[digits] = '\0';
    return ui_text(x, y, (digits << 2) + (digits << 1), str, fg, bg, false);
}

bool ui_end_card(const char *title, uint32_t score) {
    uint16_t accent = title[0] == 'B' ? UI_ACCENT : UI_ALERT;
    return ui_fill(4u, 38u, 120u, 52u, UI_PANEL) &&
           ui_fill(4u, 38u, 120u, 2u, accent) &&
           ui_fill(4u, 89u, 120u, 1u, UI_LINE) &&
           ui_text(10u, 43u, 108u, title, accent, UI_PANEL, true) &&
           ui_text(10u, 55u, 108u, "FINAL SCORE", UI_MUTED, UI_PANEL, true) &&
           ui_number(43u, 65u, 7u, score, UI_TEXT, UI_PANEL) &&
           ui_text(10u, 77u, 108u, "K0 REPLAY K1 MENU", UI_MUTED, UI_PANEL, true);
}

// Low-frequency overlays; the launcher owns the restart/menu selection.
bool ui_message_card(const char *title, const char *detail, const char *hint, uint16_t accent) {
    return ui_fill(4u, 42u, 120u, 44u, UI_PANEL) &&
           ui_fill(4u, 42u, 120u, 2u, accent) &&
           ui_fill(4u, 85u, 120u, 1u, UI_LINE) &&
           ui_text(10u, 47u, 108u, title, accent, UI_PANEL, true) &&
           ui_text(10u, 59u, 108u, detail, UI_TEXT, UI_PANEL, true) &&
           ui_text(10u, 71u, 108u, hint, UI_MUTED, UI_PANEL, true);
}

bool ui_demo_intro(const char *title, uint32_t pattern, uint16_t accent) {
    char label[] = "PATTERN 01";
    label[8] = pattern == 10u ? '1' : '0';
    label[9] = pattern == 10u ? '0' : (char)('0' + pattern);
    return ui_message_card(title, label, "K0 NEXT  K1 EXIT", accent);
}

static inline uint32_t card_x(uint32_t slot) { return (slot & 1u) ? 66u : 4u; }
static inline uint32_t card_y(uint32_t slot) { return (slot & 2u) ? 67u : 24u; }

// 24x24, 2-bit indexed image stored in physical LCD order, four pixels/byte.
static bool menu_icon(uint32_t x, uint32_t y, uint32_t index) {
    const uint8_t *src = menu_icons[index].pixels;
    const uint16_t *pal = menu_icons[index].palette;
    for (uint32_t i = 0; i < 144u; ++i) {
        uint32_t v = src[i];
        pixels[i << 1] = LCD_PACK(pal[v >> 6], pal[(v >> 4) & 3u]);
        pixels[(i << 1) + 1u] = LCD_PACK(pal[(v >> 2) & 3u], pal[v & 3u]);
    }
    return lcd_draw_rect(y, LCD_HEIGHT - x - 24u, 24u, 24u, pixels);
}

// Focus changes repaint the 2px border and label only; never redraw the icon.
static bool menu_focus(uint32_t slot, uint32_t index, bool active) {
    uint32_t x = card_x(slot), y = card_y(slot);
    uint16_t c = active ? UI_ACCENT : UI_LINE;
    return ui_fill(x + 2u, y, MENU_CARD_W - 4u, 2u, c) &&
           ui_fill(x + 2u, y + MENU_CARD_H - 2u, MENU_CARD_W - 4u, 2u, c) &&
           ui_fill(x, y + 2u, 2u, MENU_CARD_H - 4u, c) &&
           ui_fill(x + MENU_CARD_W - 2u, y + 2u, 2u, MENU_CARD_H - 4u, c) &&
           ui_text(x + 2u, y + 28u, MENU_CARD_W - 4u, apps[index].name, active ? UI_ACCENT : UI_TEXT, UI_PANEL, true);
}

static bool menu_page(uint32_t top, uint32_t selected, uint32_t previous_top) {
    char page[] = "PAGE 1/1";
    page[5] = (char)('1' + (top >> 2));
    page[7] = (char)('0' + MENU_PAGES);
    if (!app_centered_text(12u, page, UI_MUTED, UI_BG)) return false;
    for (uint32_t slot = 0; slot < MENU_VISIBLE; ++slot) {
        uint32_t x = card_x(slot), y = card_y(slot), index = top + slot;
        bool had_card = previous_top < MENU_COUNT && slot < MENU_COUNT - previous_top;
        if (index >= MENU_COUNT) {
            if (had_card && !ui_fill(x, y, MENU_CARD_W, MENU_CARD_H, UI_BG)) return false;
            continue;
        }
        if ((!had_card && !ui_fill(x + 2u, y + 2u, MENU_CARD_W - 4u, MENU_CARD_H - 4u, UI_PANEL)) ||
            !menu_icon(x + 17u, y + 3u, index) || !menu_focus(slot, index, index == selected)) return false;
    }
    return true;
}

// Compact WiFi status glyph, logical 14x10 columns packed in LCD order.
static bool menu_wifi_icon(bool connected) {
    static const uint16_t shape[10] = {
        0x03f0u,0x0c0cu,0x3003u,0x0000u,0x01e0u,
        0x0618u,0x0000u,0x00c0u,0x00c0u,0x0000u
    };
    const uint16_t green=LCD_RGB565(74,222,128);
    uint32_t n=0;
    for (uint32_t x=14u;x;--x) {
        uint16_t bit=(uint16_t)(1u<<(x-1u));
        for (uint32_t y=0;y<10u;y+=2u) {
            uint16_t a=connected && (shape[y]&bit)?green:UI_BG;
            uint16_t b=connected && (shape[y+1u]&bit)?green:UI_BG;
            pixels[n++]=LCD_PACK(a,b);
        }
    }
    return lcd_draw_rect(1u,LCD_HEIGHT-110u-14u,10u,14u,pixels);
}

static uint32_t menu_wifi_due;
static bool menu_wifi_idle(void) {
    if (net_busy() || (int32_t)(mtime_read()-menu_wifi_due)<0) return true;
    bool old=wifi_link_cached(), current=wifi_link_poll();
    // Check more frequently while associated; limit work if no ESP is attached.
    menu_wifi_due=mtime_read()+(current?5000u:15000u)*TICKS_PER_MS;
    return old==current || menu_wifi_icon(current);
}

static bool menu_frame(uint32_t top, uint32_t selected) {
    return lcd_clear(UI_BG) &&
           app_centered_text(1u, "YSYX / APPS", UI_TEXT, UI_BG) &&
           menu_wifi_icon(wifi_link_cached()) &&
           menu_page(top, selected, UINT32_MAX) &&
           ui_hint(108u, "K0 PREV   K1 NEXT", UI_MUTED, UI_BG) &&
           ui_hint(118u, "K0 + K1  ENTER", UI_MUTED, UI_BG);
}

/******************************* Key gestures *******************************/
// Read one stable state, with just one MMIO read per sample.
static uint8_t menu_keys(void) {
    uint8_t state = key_read_all(), count = 1u;
    while (count < MENU_DEBOUNCE) {
        timer_delay_ms(MENU_POLL_MS);
        uint8_t k = key_read_all();
        if (k != state) { state = k; count = 1u; }
        else ++count;
    }
    return state;
}

static void menu_release(void) {
    while (menu_keys() != 0u) {}
}

// Execute only upon full release. A simultaneous chord supersedes a single key.
static uint8_t menu_gesture(bool status_bar) {
    uint8_t state;
    do {
        state = menu_keys();
        if (!state && status_bar && !menu_wifi_idle()) return 0u;
    } while (state == 0u);
    uint8_t action = state;
    while ((state = menu_keys()) != 0u) {
        if (state == 3u) action = 3u;
    }
    return action;
}

/******************************* Public application launcher *******************************/
void app_menu(void) {
    uint32_t selected = 0u, top = 0u;
    bool network_return=false;
    for (;;) {
        key_init();
        seg_init();
        if (!network_return && !lcd_init()) return;
        network_return=false;
        if (!menu_frame(top, selected)) return;
        menu_release(); // Screen already drawn. Do not interpret the old held chord.
        menu_wifi_due=mtime_read()+1000u*TICKS_PER_MS;

        for (;;) {
            uint8_t action = menu_gesture(true);
            if (!action) return;
            if (action == 3u) break;
            // Postpone the idle probe while the user is actively navigating.
            uint32_t now=mtime_read();
            if ((int32_t)(menu_wifi_due-now)<800*(int32_t)TICKS_PER_MS)
                menu_wifi_due=now+800u*TICKS_PER_MS;
            uint32_t old = selected, old_top = top;
            if (action == 1u) selected = selected ? selected - 1u : MENU_COUNT - 1u;
            else selected = selected + 1u == MENU_COUNT ? 0u : selected + 1u;
            if (selected == old) continue;

            top = selected & ~3u;
            if (top != old_top) {
                if (!menu_page(top, selected, old_top)) return;
            } else {
                if (!menu_focus(old - top, old, false) || !menu_focus(selected - top, selected, true)) return;
            }
        }

        // Gesture is already released: no menu-confirm key leaks into the app.
        bool network_app=apps[selected].run==wifi_manager||apps[selected].run==net_test||apps[selected].run==world_info||apps[selected].run==email_app;
        if (!network_app && !lcd_clear(LCD_BLACK)) return;
        for (;;) {
            apps[selected].run();
            key_init();
            // WiFi returns on the 2s threshold; draw the menu before waiting for release.
            if (network_app) {network_return=true;break;}
            menu_release();
            if (apps[selected].run == sensor) break;
            uint8_t action;
            do { action = menu_gesture(false); } while (action == 3u);
            if (action == 2u) break;
            if (!lcd_clear(LCD_BLACK)) return;
        }
    }
}
