#include "app.h"
#include "buzzer.h"
#include "key.h"
#include "lcd.h"
#include "seg.h"
#include "timer.h"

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
    const char *name;
    const uint8_t *notes;
    uint32_t unit_ms;
} MusicTrack;

static const MusicTrack tracks[] = {
    {"Canon in C", canon, 160u},
    {"Fur Elise", elise, 140u},
    {"Turkish March", turkish, 130u},
    {"Minuet in G", minuet, 260u}
};
#define MUSIC_COUNT (sizeof(tracks) / sizeof(tracks[0]))
#define MUSIC_POLL_MS 5u
#define MUSIC_GAP_MS  20u

/******************************* Screen and track number *******************************/
// Logical coordinates match the menu's rotated LCD.
static bool music_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, LCD_CYAN);
}

static bool music_icon(void) {
    // Eighth note, centered, built from rectangles without a framebuffer.
    return music_rect(62u, 40u, 6u, 40u) &&
           music_rect(68u, 40u, 8u, 6u) &&
           music_rect(72u, 46u, 8u, 6u) &&
           music_rect(76u, 52u, 6u, 10u) &&
           music_rect(72u, 62u, 6u, 6u) &&
           music_rect(50u, 74u, 18u, 14u) &&
           music_rect(46u, 77u, 26u, 8u);
}

static bool music_label(uint32_t track) {
    // DIGIT_0 is physically the rightmost (least significant) digit.
    seg_write_char(SEG_DIGIT_0, (char)('1' + track));
    return app_centered_text(96u, tracks[track].name, LCD_WHITE, LCD_BLACK);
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

    if (!music_icon() || !music_label(track)) goto done;
    for (;;) {
        uint8_t action = music_play(&keys, &tracks[track]);
        if (!action) continue; // Repeat the same track after its 2-second rest.
        buzzer_set_hz(0u);
        if (action & 2u) break; // KEY1 (or both keys): stop and return to menu's wait.
        if (++track == MUSIC_COUNT) track = 0u;
        if (!music_label(track)) goto done;
    }

    buzzer_deinit();
    if (lcd_clear(LCD_BLACK)) app_centered_text(59u, "MUSIC OVER", LCD_WHITE, LCD_BLACK);
    return; // app_menu() waits for release and then a fresh key gesture.

done:
    buzzer_deinit();
}
