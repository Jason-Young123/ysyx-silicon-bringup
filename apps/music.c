#include "app.h"
#include "buzzer.h"
#include "key.h"
#include "lcd.h"
#include "seg.h"
#include "timer.h"
#include "ui.h"

/******************************* Melody data *******************************/
// Each byte: [duration - 1 (3 bits) | pitch (5 bits)].
// Pitch 0 = rest, 1 = B3, 2 = C4, ..., 26 = C6, 27 = A3. Pitch 31 is reserved for the end marker.
enum {
    R, B3, C4, CS4, D4, DS4, E4, F4, FS4, G4, GS4, A4, AS4, B4,
    C5, CS5, D5, DS5, E5, F5, FS5, G5, GS5, A5, AS5, B5, C6, A3
};
#define N(p, d) ((uint8_t)((((d) - 1u) << 5) | (p)))
// Keep zero available for a one-unit rest.
#define END 31u

static const uint16_t pitch_hz[] = {
    0, 247, 262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494,
    523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988, 1047, 220
};

// Pachelbel, Canon in C: bars 11-14 of the first violin melody, transposed D -> C.
// Score: https://piano.org/songs/canon-in-d/
// Public-domain underlying composition; 4/4, unit = sixteenth note.
static const uint8_t canon[] = {
    N(C5,1), N(B4,1), N(C5,1), N(C4,1), N(B3,1), N(G4,1), N(D4,1), N(E4,1),
    N(C4,1), N(C5,1), N(B4,1), N(A4,1), N(B4,1), N(E5,1), N(G5,1), N(A5,1),
    N(F5,1), N(E5,1), N(D5,1), N(F5,1), N(E5,1), N(D5,1), N(C5,1), N(B4,1),
    N(A4,1), N(G4,1), N(F4,1), N(E4,1), N(D4,1), N(F4,1), N(E4,1), N(D4,1),
    N(C4,1), N(D4,1), N(E4,1), N(F4,1), N(G4,1), N(D4,1), N(G4,1), N(F4,1),
    N(E4,1), N(A4,1), N(G4,1), N(F4,1), N(G4,1), N(F4,1), N(E4,1), N(D4,1),
    N(C4,1), N(A3,1), N(A4,1), N(B4,1), N(C5,1), N(B4,1), N(A4,1), N(G4,1),
    N(F4,1), N(E4,1), N(D4,1), N(A4,1), N(G4,1), N(A4,1), N(G4,1), N(F4,1),
    END
};

// Beethoven, Fur Elise (WoO 59): pickup + first eight bars, closing on A.
// Score: https://www.mutopiaproject.org/cgibin/piece-info.cgi?id=931
// Right-hand line; omit the left-hand arpeggios. 3/8, unit = sixteenth note.
static const uint8_t elise[] = {
    N(E5,1), N(DS5,1),
    N(E5,1), N(DS5,1), N(E5,1), N(B4,1), N(D5,1), N(C5,1),
    N(A4,1), N(R,2), N(C4,1), N(E4,1), N(A4,1),
    N(B4,1), N(R,2), N(E4,1), N(GS4,1), N(B4,1),
    N(C5,1), N(R,2), N(E4,1), N(E5,1), N(DS5,1),
    N(E5,1), N(DS5,1), N(E5,1), N(B4,1), N(D5,1), N(C5,1),
    N(A4,1), N(R,2), N(C4,1), N(E4,1), N(A4,1),
    N(B4,1), N(R,2), N(E4,1), N(C5,1), N(B4,1),
    N(A4,6), END
};

// Mozart, Rondo alla Turca (K.331): simplified upper voice, opening phrase.
// Score: https://piano.org/songs/turkish-march-k331/
// 2/4, unit = sixteenth; ornaments and chords reduced to single notes.
static const uint8_t turkish[] = {
    N(B4,1), N(A4,1), N(GS4,1), N(A4,1),
    N(C5,4), N(D5,1), N(C5,1), N(B4,1), N(C5,1),
    N(E5,4), N(F5,1), N(E5,1), N(DS5,1), N(E5,1),
    N(B5,1), N(A5,1), N(GS5,1), N(A5,1), N(B5,1), N(A5,1), N(GS5,1), N(A5,1),
    N(C6,2), N(A5,2), N(C6,4),
    N(B5,2), N(A5,2), N(G5,2), N(A5,2),
    N(B5,2), N(A5,2), N(G5,2), N(A5,2),
    N(B5,2), N(A5,2), N(G5,2), N(FS5,2),
    N(E5,4), N(E5,2), N(F5,2),
    N(G5,2), N(G5,2), N(A5,1), N(G5,1), N(F5,1), N(E5,1),
    N(D5,4), N(E5,2), N(F5,2),
    N(G5,2), N(G5,2), N(A5,1), N(G5,1), N(F5,1), N(E5,1),
    N(D5,4), N(C5,2), N(D5,2),
    N(E5,2), N(E5,2), N(F5,1), N(E5,1), N(D5,1), N(C5,1),
    N(B4,4), N(C5,2), N(D5,2),
    N(E5,2), N(E5,2), N(F5,1), N(E5,1), N(D5,1), N(C5,1),
    N(B4,2), N(B4,1), N(A4,1), N(GS4,1), N(A4,3), END
};

// Christian Petzold, Minuet in G (BWV Anh.114): first 16 bars, treble melody.
// Score: https://piano.org/songs/minuet-in-g/
// 3/4, unit = eighth note; omit ornaments.
static const uint8_t minuet[] = {
    N(D5,2), N(G4,1), N(A4,1), N(B4,1), N(C5,1),
    N(D5,2), N(G4,2), N(G4,2),
    N(E5,2), N(C5,1), N(D5,1), N(E5,1), N(FS5,1),
    N(G5,2), N(G4,2), N(G4,2),
    N(C5,2), N(D5,1), N(C5,1), N(B4,1), N(A4,1),
    N(B4,2), N(C5,1), N(B4,1), N(A4,1), N(G4,1),
    N(FS4,2), N(G4,1), N(A4,1), N(B4,1), N(G4,1),
    N(A4,6),
    N(D5,2), N(G4,1), N(A4,1), N(B4,1), N(C5,1),
    N(D5,2), N(G4,2), N(G4,2),
    N(E5,2), N(C5,1), N(D5,1), N(E5,1), N(FS5,1),
    N(G5,2), N(G4,2), N(G4,2),
    N(C5,2), N(D5,1), N(C5,1), N(B4,1), N(A4,1),
    N(B4,2), N(C5,1), N(B4,1), N(A4,1), N(G4,1),
    N(A4,2), N(B4,1), N(A4,1), N(G4,1), N(FS4,1),
    N(G4,6), END
};

typedef struct {
    const char *name, *composer;
    const uint8_t *notes;
    uint32_t unit_ms;
} MusicTrack;

static const MusicTrack tracks[] = {
    {"Canon in C", "Pachelbel", canon, 250u},
    {"Fur Elise", "Beethoven", elise, 160u},
    {"Turkish March", "Mozart", turkish, 130u},
    {"Minuet in G", "Petzold", minuet, 260u}
};
#define MUSIC_COUNT (sizeof(tracks) / sizeof(tracks[0]))
#define MUSIC_POLL_MS 5u
#define MUSIC_GAP_MS  20u

/******************************* Music player UI *******************************/
#define ART_SIZE 36u
#define MELODY_W 112u
#define MELODY_H 22u

// One small packed RGB565 transfer buffer, reused by cover and melody.
// All LCD work happens outside music_play()/music_wait(), never on the note path.
static uint32_t music_pixels[MELODY_W*MELODY_H/2u];
_Static_assert(ART_SIZE*ART_SIZE<=MELODY_W*MELODY_H,"Cover fits shared buffer");

static const struct {uint16_t accent,sleeve,groove;} music_colors[]={
    {UI_ACCENT,LCD_RGB565(30,74,73),LCD_RGB565(79,119,117)},
    {LCD_RGB565(196,166,249),LCD_RGB565(65,47,100),LCD_RGB565(113,94,151)},
    {LCD_RGB565(255,193,91),LCD_RGB565(105,69,32),LCD_RGB565(157,117,68)},
    {LCD_RGB565(120,178,255),LCD_RGB565(36,64,109),LCD_RGB565(79,110,160)}
};

// Original 36x36 vinyl artwork: 2-bit indices, LCD physical pixel order.
static const uint8_t record_art[ART_SIZE*ART_SIZE/4u]={
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x15u,0x55u,0x54u,0x00u,0x00u,0x00u,0x00u,0x00u,0x01u,0x55u,0x55u,
    0x55u,0x40u,0x00u,0x00u,0x00u,0x00u,0x15u,0x5Au,0xAAu,0xA5u,0x54u,0x00u,0x00u,0x00u,0x00u,0x56u,
    0xA9u,0x55u,0x6Au,0x95u,0x00u,0x00u,0x00u,0x05u,0x5Au,0x55u,0x55u,0x55u,0xA5u,0x50u,0x00u,0x00u,
    0x05u,0x69u,0x5Au,0xAAu,0xA5u,0x69u,0x50u,0x00u,0x00u,0x15u,0x95u,0xA9u,0x55u,0x6Au,0x56u,0x54u,
    0x00u,0x00u,0x56u,0x56u,0x95u,0x55u,0x56u,0x95u,0x95u,0x00u,0x00u,0x5Au,0x59u,0x56u,0xAAu,0x95u,
    0x65u,0xA5u,0x00u,0x01u,0x69u,0x65u,0x69u,0x55u,0x69u,0x59u,0x69u,0x40u,0x01u,0x65u,0xA5u,0xA5u,
    0xFFu,0x5Au,0x5Au,0x59u,0x40u,0x05u,0x65u,0x96u,0x9Fu,0xFFu,0xF6u,0x96u,0x59u,0x50u,0x05u,0xA6u,
    0x96u,0x7Fu,0xFFu,0xFDu,0x96u,0x9Au,0x50u,0x05u,0x96u,0x59u,0x7Fu,0xFFu,0xFDu,0x65u,0x96u,0x50u,
    0x06u,0x96u,0x59u,0xFFu,0xFFu,0xFFu,0x65u,0x96u,0x50u,0x06u,0x96u,0x59u,0xFFu,0xD7u,0xFFu,0x65u,
    0x96u,0x50u,0x05u,0xA6u,0x59u,0xFFu,0xD7u,0xFFu,0x65u,0x96u,0x50u,0x05u,0xAAu,0x59u,0xFFu,0xFFu,
    0xFFu,0x65u,0x96u,0x50u,0x05u,0x9Au,0x59u,0x7Fu,0xFFu,0xFDu,0x65u,0x96u,0x50u,0x05u,0xA6u,0x96u,
    0x7Fu,0xFFu,0xFDu,0x96u,0x9Au,0x50u,0x05u,0x65u,0xA6u,0x9Fu,0xFFu,0xF6u,0x96u,0x59u,0x50u,0x01u,
    0x65u,0xA9u,0xA5u,0xFFu,0x5Au,0x5Au,0x59u,0x40u,0x01u,0x69u,0x6Au,0x69u,0x55u,0x69u,0x59u,0x69u,
    0x40u,0x00u,0x5Au,0x5Au,0x96u,0xAAu,0x95u,0x65u,0xA5u,0x00u,0x00u,0x56u,0x56u,0xA5u,0x55u,0x56u,
    0x95u,0x95u,0x00u,0x00u,0x15u,0x95u,0xA9u,0x55u,0x6Au,0x56u,0x54u,0x00u,0x00u,0x05u,0x69u,0x5Au,
    0xAAu,0xA5u,0x69u,0x50u,0x00u,0x00u,0x05u,0x5Au,0x56u,0x95u,0x55u,0xA5u,0x50u,0x00u,0x00u,0x00u,
    0x56u,0xA9u,0xA5u,0x6Au,0x95u,0x00u,0x00u,0x00u,0x00u,0x15u,0x5Au,0xAAu,0xA5u,0x54u,0x00u,0x00u,
    0x00u,0x00u,0x01u,0x55u,0x5Au,0x55u,0x40u,0x00u,0x00u,0x00u,0x00u,0x00u,0x15u,0x55u,0x54u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,
};
static bool music_cover(uint32_t track) {
    const uint16_t palette[]={music_colors[track].sleeve,LCD_RGB565(12,16,24),music_colors[track].groove,music_colors[track].accent};
    for(uint32_t i=0;i<sizeof(record_art);++i) {
        uint8_t v=record_art[i];
        music_pixels[i*2u]=LCD_PACK(palette[v>>6],palette[(v>>4)&3u]);
        music_pixels[i*2u+1u]=LCD_PACK(palette[(v>>2)&3u],palette[v&3u]);
    }
    return lcd_draw_rect(23u,LCD_HEIGHT-7u-ART_SIZE,ART_SIZE,ART_SIZE,music_pixels);
}

static uint32_t music_units(const MusicTrack *t) {
    uint32_t units=0;
    for(const uint8_t *p=t->notes;*p!=END;++p) units+=(*p>>5)+1u;
    return units;
}
static bool music_melody(uint32_t track,uint32_t total) {
    // Time-normalized pitch contour from actual encoded notes, not a fake audio
    // spectrum. Expand into a bounded column table in the cold UI path.
    const uint8_t *p=tracks[track].notes;
    uint8_t pitch[MELODY_W],event=*p++;
    uint32_t end=(event>>5)+1u,lo=UINT32_MAX,hi=0u;
    for(uint32_t x=0;x<MELODY_W;++x) {
        uint32_t t=(x*total)/MELODY_W;
        while(t>=end&&*p!=END) {event=*p++;end+=(event>>5)+1u;}
        uint32_t code=event&31u;
        // Pitch codes B3..C6 are sequential semitones; A3 is special.
        uint32_t n=code==R?0u:code==A3?1u:code+2u;
        if(n) {
            if(n<lo) lo=n;
            if(n>hi) hi=n;
        }
        pitch[x]=(uint8_t)n;
    }
    uint16_t accent=music_colors[track].accent,base=UI_FIELD,grid=LCD_RGB565(34,49,67);
    uint32_t idx=0,range=hi>lo?hi-lo:1u;
    for(uint32_t x=MELODY_W;x;--x) {
        uint32_t n=pitch[x-1u],top=n?2u+(hi-n)*17u/range:MELODY_H;
        for(uint32_t y=0;y<MELODY_H;y+=2u) {
            uint16_t a=(y==5u||y==11u||y==17u)?grid:base;
            uint16_t b=(y+1u==5u||y+1u==11u||y+1u==17u)?grid:base;
            if(n&&y>=top&&y<top+2u) a=accent;
            if(n&&y+1u>=top&&y+1u<top+2u) b=accent;
            music_pixels[idx++]=LCD_PACK(a,b);
        }
    }
    return lcd_draw_rect(78u,LCD_HEIGHT-8u-MELODY_W,MELODY_H,MELODY_W,music_pixels);
}
static bool music_frame(void) {
    return lcd_clear(UI_BG)&&ui_text(5u,2u,84u,"MUSIC PLAYER",UI_ACCENT,UI_BG,false)&&
           ui_text(96u,2u,28u,"LOOP",UI_MUTED,UI_BG,true)&&ui_fill(5u,15u,118u,1u,UI_LINE)&&
           ui_fill(4u,19u,120u,43u,UI_PANEL)&&ui_fill(4u,66u,120u,37u,UI_PANEL)&&
           ui_text(8u,67u,54u,"MELODY",UI_MUTED,UI_PANEL,false)&&
           ui_hint(116u,"K0 NEXT | K1 EXIT",UI_MUTED,UI_BG);
}
static bool music_label(uint32_t track) {
    const MusicTrack *t=&tracks[track];
    uint16_t accent=music_colors[track].accent;
    uint32_t total=music_units(t),seconds=(total*t->unit_ms+500u)/1000u;
    char id[]="C01 / 04",duration[]="00:00";
    id[2]=(char)('1'+track);
    duration[0]=(char)('0'+(seconds/600u)%10u);duration[1]=(char)('0'+(seconds/60u)%10u);
    duration[3]=(char)('0'+seconds/10u%6u);duration[4]=(char)('0'+seconds%10u);
    // DIGIT_0 is physically the rightmost (least significant) digit.
    seg_write_char(SEG_DIGIT_0, (char)('1' + track));
    if(!music_cover(track)||!ui_text(46u,21u,78u,id,accent,UI_PANEL,false)||
       !ui_text(46u,34u,78u,t->name,UI_TEXT,UI_PANEL,false)||
       !ui_text(46u,47u,78u,t->composer,UI_MUTED,UI_PANEL,false)||
       !ui_text(86u,67u,34u,duration,UI_TEXT,UI_PANEL,true)||!music_melody(track,total)) return false;
    for(uint32_t i=0;i<MUSIC_COUNT;++i)
        if(!ui_fill(38u+i*14u,107u,10u,3u,i==track?accent:UI_LINE)) return false;
    return true;
}

/******************************* Interruptible note timing *******************************/
typedef struct {
    uint32_t poll_at;
    uint8_t sample, stable, count;
} MusicKeys;

// Three consecutive samples (5 ms apart); emit a press once, not on hold.
static uint8_t music_keys(MusicKeys *keys, uint32_t now) {
    if ((int32_t)(now - keys->poll_at) < 0) return 0u;
    keys->poll_at = now + MUSIC_POLL_MS * TICKS_PER_MS;
    uint8_t state = key_read_all();
    if (state != keys->sample) {
        keys->sample = state;
        keys->count = 1u;
    } else if (keys->count < 3u) {
        if (++keys->count == 3u && state != keys->stable) {
            uint8_t pressed = state & ~keys->stable;
            keys->stable = state;
            return pressed;
        }
    }
    return 0u;
}

static uint8_t music_wait(MusicKeys *keys, uint32_t ms) {
    uint32_t deadline = mtime_read() + ms * TICKS_PER_MS;
    for (;;) {
        uint32_t now = mtime_read();
        uint8_t action = music_keys(keys, now);
        if (action) return action;
        if ((int32_t)(now - deadline) >= 0) return 0u;
    }
}

static uint8_t music_play(MusicKeys *keys, const MusicTrack *track) {
    const uint8_t *p = track->notes;
    for (;;) {
        uint8_t event = *p++;
        if (event == END) {
            buzzer_set_hz(0u);
            return music_wait(keys, 2000u);
        }
        uint32_t hz = pitch_hz[event & 31u], ms = ((event >> 5) + 1u) * track->unit_ms;
        buzzer_set_hz(hz);
        uint8_t action = music_wait(keys, hz ? ms - MUSIC_GAP_MS : ms);
        if (action) return action;
        if (hz) {
            buzzer_set_hz(0u);
            if ((action = music_wait(keys, MUSIC_GAP_MS))) return action;
        }
    }
}

/******************************* Music Player *******************************/
void music(void) {
    uint32_t track = 0u;
    key_init();
    seg_init(); // All four digits are blank on entry.
    seg_write_char(SEG_DIGIT_2, 'C');
    seg_write_char(SEG_DIGIT_1, '0');
    buzzer_init();
    MusicKeys keys = {mtime_read(), 0u, 0u, 0u};

    if (!music_frame() || !music_label(track)) goto done;
    for (;;) {
        uint8_t action = music_play(&keys, &tracks[track]);
        if (!action) continue; // Repeat the same track after its 2-second rest.
        buzzer_set_hz(0u);
        if (action & 2u) break; // KEY1 (or both keys): stop and return to menu's wait.
        if (++track == MUSIC_COUNT) track = 0u;
        if (!music_label(track)) goto done;
    }

    buzzer_deinit();
    if(lcd_clear(UI_BG)) (void)ui_message_card("MUSIC OVER", "MUSIC PLAYER", "K0 REPLAY K1 MENU", UI_ACCENT);
    return; // app_menu() handles replay or menu.

done:
    buzzer_deinit();
}
