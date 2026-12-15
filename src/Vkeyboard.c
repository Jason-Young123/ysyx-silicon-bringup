#include "Vkeyboard.h"
#include "key.h"
#include "timer.h"
#include "ui.h"
#include "ui_scene.h"

#pragma GCC optimize ("Os")

// Gesture recognizer shared by the keyboard and WiFi Manager.
#define MS(n) ((n)*TICKS_PER_MS)
#define DB MS(15u)
#define HOLD MS(400u)
#define REPEAT MS(105u)
#define CHORD MS(2000u)

static key_action_t single(uint8_t k) { return k == 1u ? KG_K0 : KG_K1; }

key_action_t key_gesture_step(key_gesture_t *s, uint8_t raw, uint32_t now, bool repeat) {
    raw &= 3u;
    if (raw != s->candidate) { s->candidate = raw; s->changed = now; }
    uint8_t prev = s->stable;
    if (now - s->changed >= DB) s->stable = s->candidate;
    uint8_t k = s->stable;
    if (s->blocked) {
        if (!k) { s->blocked = false; s->held = 0; s->chord = false; s->repeated = false; }
        return KG_NONE;
    }
    if (k == 3u && !s->chord) {
        s->chord = true; s->chord_at = now; s->held = 3u;
    }
    if (s->chord) {
        if (k == 3u && now - s->chord_at >= CHORD) {
            s->blocked = true; s->chord = false; return KG_BOTH_LONG;
        }
        if (prev == 3u && k != 3u) {
            s->chord = false; s->held = 0; s->blocked = k != 0u;
            return now - s->chord_at >= CHORD ? KG_BOTH_LONG : KG_BOTH;
        }
        return KG_NONE;
    }
    if (k && k != prev) {
        s->held = k; s->repeat_at = now + HOLD; s->repeated = false;
    }
    if (k && repeat && (int32_t)(now - s->repeat_at) >= 0) {
        s->repeated = true; s->repeat_at = now + REPEAT; return single(k);
    }
    if (!k && prev && s->held) {
        uint8_t old = s->held; s->held = 0;
        if (s->repeated) { s->repeated = false; return KG_NONE; }
        return single(old);
    }
    return KG_NONE;
}

#ifndef KEY_GESTURE_HOST_TEST
void key_gesture_reset(key_gesture_t *s) {
    uint8_t n = 0;
    while (n < 4u) {
        timer_delay_ms(5u);
        n = key_read_all() ? 0u : n+1u;
    }
    *s = (key_gesture_t){0};
    s->changed = mtime_read();
}

key_action_t key_gesture_wait(key_gesture_t *s, bool repeat) {
    for (;;) {
        key_action_t a = key_gesture_step(s, key_read_all(), mtime_read(), repeat);
        if (a != KG_NONE) return a;
        timer_delay_ms(5u);
    }
}

#define COLS 6u
#define CELLS 42u
#define VK_SELECTED UI_ACCENT
#define VK_COMMAND LCD_RGB565(37, 65, 88)
#define VK_CELL LCD_RGB565(30, 41, 59)

static const char lower_keys[] = "abcdefghijklmnopqrstuvwxyz0123456789";
static const char upper_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
static const char symbol_keys[] = "!@#$%^&*()-_=+[]{}\\|;:'\",.<>/?`~0123";
_Static_assert(sizeof(lower_keys)==37u && sizeof(upper_keys)==37u && sizeof(symbol_keys)==37u, "36 character keys per page");
static const char *const commands[] = {"ABC", "!?#", "SP", "DEL", "OK", "ESC"};

static const char *keyboard_chars(uint8_t mode) {
    return mode == 2u ? symbol_keys : mode == 1u ? upper_keys : lower_keys;
}

static bool cell(uint8_t pos, uint8_t mode, bool selected,bool capture) {
    uint32_t x = 4u + (pos % COLS)*20u, y = 27u + (pos / COLS)*12u;
    uint16_t bg = selected ? VK_SELECTED : pos >= 36u ? VK_COMMAND : VK_CELL;
    char letter[2] = {0, 0};
    const char *label;
    if (pos < 36u) { letter[0] = keyboard_chars(mode)[pos]; label = letter; }
    else if (pos == 36u) label = mode == 1u ? "abc" : "ABC";
    else if (pos == 37u) label = mode == 2u ? "a-z" : "!?#";
    else label = commands[pos-36u];
    if(capture)return uis_text(x,y,18u,label,selected?UI_BG:UI_TEXT,bg,true);
    uis_invalidate();return ui_text(x,y,18u,label,selected?UI_BG:UI_TEXT,bg,true);
}

static bool password_field(const char *buf, uint32_t n, bool masked, bool last, bool short_error,bool capture) {
    char display[16];
    uint32_t count = n < 15u ? n : 15u, start = n - count;
    for (uint32_t i=0; i<count; ++i) display[i] = masked && !(last && i+1u == count) ? '*' : buf[start+i];
    display[count] = 0;
    if(capture)return uis_text(4u,14u,94u,n?display:"Enter text",short_error?UI_ALERT:UI_TEXT,UI_FIELD,false)&&uis_number(100u,14u,3u,n,UI_MUTED,UI_FIELD);
    uis_invalidate();return ui_text(4u, 14u, 94u, n ? display : "Enter text", short_error ? UI_ALERT : UI_TEXT, UI_FIELD, false) &&
           ui_number(100u, 14u, 3u, n, UI_MUTED, UI_FIELD);
}

// 0x82 is the shared down-arrow glyph; '>' is the matching right arrow.
#define VK_HINT "K0 \x82 K1 > BOTH OK"
static bool draw(const char *title,const char *buf,uint32_t n,bool masked,uint8_t mode,uint8_t pos,bool reveal,bool short_error,bool full_error) {
    if(!uis_begin(UI_BG)||!uis_text(4u,1u,120u,title,UI_TEXT,UI_BG,true)||
       !password_field(buf,n,masked,reveal,short_error,true))return false;
    for(uint8_t i=0;i<CELLS;++i)if(!cell(i,mode,i==pos,true))return false;
    return uis_text(4u,113u,120u,short_error?"TOO SHORT":full_error?"INPUT FULL":VK_HINT,short_error||full_error?UI_ALERT:UI_MUTED,UI_BG,true)&&uis_present();
}
static bool keyboard_hint(const char *s,uint16_t fg) {uis_invalidate();return ui_text(4u,113u,120u,s,fg,UI_BG,true);}

static void clear_buf(char *buf, uint32_t cap) {
    volatile char *p = buf;
    while (cap--) *p++ = 0;
}

static vkeyboard_result_t read_impl(const char *title, char *buf, uint32_t cap, uint32_t min_chars, bool masked, bool reveal_last) {
    if (!buf || !cap || min_chars >= cap) return VKEYBOARD_CANCEL;
    uint32_t n = 0;
    while (n+1u < cap && buf[n]) ++n;
    buf[n] = 0;
    uint8_t mode = 0, pos = 0;
    key_gesture_t g;
    key_init(); key_gesture_reset(&g);
    if (!draw(title ? title : "Keyboard",buf,n,masked,mode,pos,false,false,false)) goto error;
    bool reveal = false, short_error = false, full_error = false;
    uint32_t reveal_until = 0;
    for (;;) {
        key_action_t action = key_gesture_step(&g,key_read_all(),mtime_read(),true);
        if (reveal && (int32_t)(mtime_read()-reveal_until)>=0) {
            reveal = false;
            if (!password_field(buf,n,masked,false,short_error,false)) goto error;
        }
        if (action == KG_NONE) { timer_delay_ms(5u); continue; }
        if (action == KG_BOTH_LONG || (action == KG_BOTH && pos == 41u)) {
            clear_buf(buf,cap); return VKEYBOARD_CANCEL;
        }
        if (action == KG_K0 || action == KG_K1) {
            uint8_t old = pos;
            pos = action == KG_K1 ? (pos % COLS == COLS-1u ? pos-(COLS-1u) : pos+1u) : (pos+COLS >= CELLS ? pos+COLS-CELLS : pos+COLS);
            if (!cell(old,mode,false,false) || !cell(pos,mode,true,false)) goto error;
            continue;
        }
        if (action != KG_BOTH) continue;
        if (pos == 36u || pos == 37u) {
            mode = pos == 36u ? (mode == 1u ? 0u : 1u) : (mode == 2u ? 0u : 2u);
            if(!draw(title?title:"Keyboard",buf,n,masked,mode,pos,reveal,short_error,full_error))goto error;
            continue;
        }
        if (pos == 40u) {
            if (n >= min_chars) { key_gesture_reset(&g); return VKEYBOARD_OK; }
            short_error = true; reveal = false;
            if (!keyboard_hint("TOO SHORT",UI_ALERT) || !password_field(buf,n,masked,false,true,false)) goto error;
            continue;
        }
        if (pos == 39u) {
            if (n) buf[--n] = 0;
            reveal = false;
        } else if (n+1u < cap) {
            buf[n++] = pos == 38u ? ' ' : keyboard_chars(mode)[pos]; buf[n] = 0;
            reveal = masked && reveal_last; reveal_until = mtime_read() + 700u*TICKS_PER_MS;
        } else {
            full_error = true;
            if (!keyboard_hint("INPUT FULL",UI_ALERT)) goto error;
            continue;
        }
        if (short_error || full_error) {
            short_error = full_error = false;
            if (!keyboard_hint(VK_HINT,UI_MUTED)) goto error;
        }
        if (!password_field(buf,n,masked,reveal,false,false)) goto error;
    }
error:
    clear_buf(buf,cap); key_gesture_reset(&g); return VKEYBOARD_DRAW_ERROR;
}
vkeyboard_result_t vkeyboard_read(const char *title,char *buf,uint32_t cap,uint32_t min_chars,bool masked) {
    return read_impl(title,buf,cap,min_chars,masked,true);
}
vkeyboard_result_t vkeyboard_read_secret(const char *title,char *buf,uint32_t cap,uint32_t min_chars) {
    return read_impl(title,buf,cap,min_chars,true,false);
}
#endif // KEY_GESTURE_HOST_TEST
