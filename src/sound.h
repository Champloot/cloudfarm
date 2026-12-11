// sound.h: sounds made in code, no files. A click for a letter (higher for
// each next letter), a chime for a catch or a pop, a thud, a buzz for a typo.
// Included once into the game, after screen.h.

#include <stdlib.h>

enum { S_KEY, S_CATCH, S_HIT, S_TYPO, NSOUNDS };
static Sound sounds[NSOUNDS];
static int sound_ok;
static double sound_volume = 0.5;

static double noise(void) { return rand() / (double)RAND_MAX * 2 - 1; }

static Sound make_sound(int kind) {
    int rate = 22050, n = kind == S_KEY ? rate / 30 : kind == S_CATCH ? rate / 5 : kind == S_HIT ? rate / 4 : rate / 8;
    short *d = MemAlloc((unsigned)n * sizeof *d);
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate, k = (double)i / n, v;
        double env = (1 - k) * (1 - k);
        if (kind == S_KEY) v = sin(2 * PI * 1200 * t) * env + 0.3 * noise() * env;
        else if (kind == S_CATCH) v = (sin(2 * PI * (k < 0.4 ? 660 : 990) * t) + 0.5 * sin(2 * PI * 1320 * t)) * 0.6 * (1 - k);
        else if (kind == S_HIT) v = (sin(2 * PI * (90 - 40 * k) * t) + 0.5 * noise()) * env;
        else v = (fmod(t * 140, 1) < 0.5 ? 0.5 : -0.5) * (1 - k);
        d[i] = (short)(fmax(-1, fmin(1, v)) * 12000);
    }
    Wave w = {(unsigned)n, (unsigned)rate, 16, 1, d};
    Sound s = LoadSoundFromWave(w);
    MemFree(d);
    return s;
}

static void sound_open(void) {
    if (sound_volume <= 0) return;
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    for (int i = 0; i < NSOUNDS; i++) sounds[i] = make_sound(i);
    SetMasterVolume((float)sound_volume);
    sound_ok = 1;
}

static void sound_close(void) { if (sound_ok) CloseAudioDevice(); }

static void play(int kind, double pitch) {
    if (!sound_ok) return;
    SetSoundPitch(sounds[kind], (float)pitch);
    PlaySound(sounds[kind]);
}
