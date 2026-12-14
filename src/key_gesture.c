#include "key_gesture.h"
#include "timer.h"
#include "key.h"

#define MS(n) ((n)*TICKS_PER_MS)
#define DB MS(15u)
#define DOUBLE MS(260u)
#define HOLD MS(400u)
#define REPEAT MS(105u)
#define CHORD MS(2000u)

static key_action_t single(uint8_t k) { return k == 1u ? KG_K0 : KG_K1; }

key_action_t key_gesture_step(key_gesture_t *s, uint8_t raw, uint32_t now, bool doubles, bool repeat) {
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
        s->chord = true; s->chord_at = now; s->pending = 0; s->held = 3u;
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
    // A different second key resolves the earlier single; tracking of the new key is retained.
    if (k && k != prev) {
        s->held = k; s->pressed = now; s->repeat_at = now + HOLD; s->repeated = false;
        if (s->pending && (s->pending != k || now - s->pending_at > DOUBLE)) {
            uint8_t old = s->pending; s->pending = 0; return single(old);
        }
    }
    if (k && repeat && (int32_t)(now - s->repeat_at) >= 0) {
        s->pending = 0; s->repeated = true; s->repeat_at = now + REPEAT; return single(k);
    }
    if (!k && prev && s->held) {
        uint8_t old = s->held; s->held = 0;
        if (s->repeated) { s->repeated = false; return KG_NONE; }
        if (!doubles) return single(old);
        if (s->pending == old && s->pressed - s->pending_at <= DOUBLE) {
            s->pending = 0; return old == 1u ? KG_DOUBLE0 : KG_DOUBLE1;
        }
        if (s->pending) {
            uint8_t first = s->pending; s->pending = old; s->pending_at = now; return single(first);
        }
        s->pending = old; s->pending_at = now;
    }
    // If a second press started in time, wait for its release (or hold).
    if (!k && s->pending && now - s->pending_at >= DOUBLE) {
        uint8_t old = s->pending; s->pending = 0; return single(old);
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
key_action_t key_gesture_wait(key_gesture_t *s, bool doubles, bool repeat) {
    for (;;) {
        key_action_t a = key_gesture_step(s, key_read_all(), mtime_read(), doubles, repeat);
        if (a != KG_NONE) return a;
        timer_delay_ms(5u);
    }
}
#endif
