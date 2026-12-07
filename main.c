/* Conductor - the TrimUI Brick composes and conducts; the FM-1 (Tonitor) is the ensemble.
 * SDL2 shell: screen, buttons, saved settings, and a timing thread that runs the
 * composer and sends MIDI over USB. */
#include <SDL.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include "composer.h"
#include "scene.h"
#include "midi.h"

enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y,
       B_L1, B_R1, B_L2, B_R2, B_START, B_SELECT, B_MENU, B_COUNT };
static const char *BNAME[B_COUNT] = { "up","down","left","right","a","b","x","y",
                                      "l1","r1","l2","r2","start","select","menu" };

static volatile int running = 1;
static int held[B_COUNT];
static int nintendo_labels = 1;
static int raw_btn[B_COUNT];
static int raw_l2_axis = 2, raw_r2_axis = 5;
static int channel[NSECT] = { 1, 2, 3, 4, 5, 6 };

static SDL_mutex *mtx;
static Uint64 perf0;
static double clock_now(void) { return (double)(SDL_GetPerformanceCounter() - perf0) / (double)SDL_GetPerformanceFrequency(); }

/* saved settings */
static int s_programme = 0, s_concert = 1, s_voices = 8;
static double s_density = 0;

static int selected = S_SOLOIST;
static char toast[48];
static float toast_t;
static int select_start_combo;

static void on_signal(int s) { (void)s; running = 0; }

static void say(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    vsnprintf(toast, sizeof(toast), fmt, ap);
    va_end(ap);
    toast_t = 2.2f;
}

/* ---------- settings ---------- */

static void load_config(void)
{
    int def[B_COUNT] = { -1, -1, -1, -1, 1, 0, 3, 2, 4, 5, -1, -1, 7, 6, 8 };
    memcpy(raw_btn, def, sizeof(def));
    FILE *f = fopen("controls.cfg", "r");
    if (!f) return;
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        char k[32], v[96];
        if (line[0] == '#' || sscanf(line, " %31[^= ] = %95[^\n]", k, v) != 2) continue;
        if (!strcmp(k, "labels")) nintendo_labels = !strncmp(v, "nintendo", 8);
        else if (!strcmp(k, "raw_l2_axis")) raw_l2_axis = atoi(v);
        else if (!strcmp(k, "raw_r2_axis")) raw_r2_axis = atoi(v);
        else if (!strcmp(k, "channels")) {
            int c[NSECT];
            if (sscanf(v, "%d %d %d %d %d %d", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5]) == NSECT)
                for (int i = 0; i < NSECT; i++) channel[i] = c[i] < 1 ? 1 : c[i] > 16 ? 16 : c[i];
        }
        else if (!strncmp(k, "raw_", 4))
            for (int i = 0; i < B_COUNT; i++) if (!strcmp(k + 4, BNAME[i])) raw_btn[i] = atoi(v);
    }
    fclose(f);
}

static void load_state(void)
{
    FILE *f = fopen("state.txt", "r");
    if (!f) return;
    char k[32]; double d;
    while (fscanf(f, "%31s %lf", k, &d) == 2) {
        if (!strcmp(k, "programme")) s_programme = (int)d;
        else if (!strcmp(k, "concert")) s_concert = (int)d;
        else if (!strcmp(k, "voices")) s_voices = (int)d;
        else if (!strcmp(k, "density")) s_density = d;
    }
    fclose(f);
}

static void save_state(const ComposerView *v)
{
    FILE *f = fopen("state.txt", "w");
    if (!f) return;
    fprintf(f, "programme %d\nconcert %d\nvoices %d\ndensity %.2f\n", v->programme_index, v->concert, s_voices, v->density);
    fclose(f);
}

/* ---------- MIDI out (called by the composer, with mtx held) ---------- */

static void emit(void *ud, int on, int sec, int note, int vel)
{
    (void)ud;
    if (!midi_is_open()) return;
    if (on) midi_note_on(channel[sec], note, vel);
    else midi_note_off(channel[sec], note);
}

static int timing_thread(void *ud)
{
    (void)ud;
    while (running) {
        SDL_LockMutex(mtx);
        composer_update(clock_now());
        SDL_UnlockMutex(mtx);
        SDL_Delay(2);
    }
    return 0;
}

static void try_connect(void)
{
    MidiPort ports[8];
    int n = midi_scan(ports, 8);
    static int last_n = -1;
    if (n != last_n) {
        printf("scan: %d MIDI port(s)\n", n);
        for (int i = 0; i < n; i++) printf("  %s  %s\n", ports[i].path, ports[i].name);
        last_n = n;
    }
    if (n > 0 && midi_open(&ports[0])) {
        midi_all_off();
        say("the ensemble is here");
    }
}

/* ---------- input ---------- */

static int next_used(int from, int dir)
{
    ComposerView v; composer_view(&v);
    int s = from;
    for (int i = 0; i < NSECT; i++) {
        s = (s + dir + NSECT) % NSECT;
        if (v.used[s]) return s;
    }
    return from;
}

static void press(int b)
{
    if (b < 0 || b >= B_COUNT || held[b]) return;
    held[b] = 1;
    if (held[B_SELECT] && held[B_START]) { running = 0; select_start_combo = 1; return; }
    double now = clock_now();
    SDL_LockMutex(mtx);
    switch (b) {
    case B_LEFT: case B_UP:    selected = next_used(selected, -1); say("%s", SECTION_NAMES[selected]); break;
    case B_RIGHT: case B_DOWN: selected = next_used(selected, 1);  say("%s", SECTION_NAMES[selected]); break;
    case B_A: composer_cue(selected, now); say("cue: %s", SECTION_NAMES[selected]); break;
    case B_B: {
        composer_toggle_hush(selected);
        ComposerView v; composer_view(&v);
        say("%s %s", SECTION_NAMES[selected], v.hushed[selected] ? "rests" : "plays");
        break; }
    case B_X: {
        ComposerView v; composer_view(&v);
        composer_next(now);
        say("next: %s", composer_name(v.programme_index + 1));
        break; }
    case B_Y: composer_crescendo(1); say("crescendo"); break;
    case B_L1: composer_density(-0.1); say("sparser"); break;
    case B_R1: composer_density(0.1); say("fuller"); break;
    case B_L2: if (s_voices > 3) s_voices--; composer_set_voices(s_voices); say("ensemble size %d", s_voices); break;
    case B_R2: if (s_voices < 12) s_voices++; composer_set_voices(s_voices); say("ensemble size %d", s_voices); break;
    case B_START: s_concert = !s_concert; composer_set_concert(s_concert); say(s_concert ? "concert mode" : "stay on this programme"); break;
    case B_SELECT: break;   /* acts on release, so Select + Start can quit */
    }
    SDL_UnlockMutex(mtx);
}

static void release(int b)
{
    if (b < 0 || b >= B_COUNT || !held[b]) return;
    held[b] = 0;
    SDL_LockMutex(mtx);
    if (b == B_Y) composer_crescendo(0);
    if (b == B_SELECT && !select_start_combo) { composer_new_key(clock_now()); say("new key"); }
    if (b == B_SELECT) select_start_combo = 0;
    SDL_UnlockMutex(mtx);
}

static int swap_label(int b)
{
    if (!nintendo_labels) return b;
    switch (b) { case B_A: return B_B; case B_B: return B_A; case B_X: return B_Y; case B_Y: return B_X; }
    return b;
}

static int key_to_btn(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP: return B_UP;   case SDLK_DOWN: return B_DOWN;
    case SDLK_LEFT: return B_LEFT; case SDLK_RIGHT: return B_RIGHT;
    case SDLK_z: return B_A; case SDLK_x: return B_B; case SDLK_a: return B_X; case SDLK_s: return B_Y;
    case SDLK_q: return B_L1; case SDLK_w: return B_R1; case SDLK_1: return B_L2; case SDLK_2: return B_R2;
    case SDLK_RETURN: return B_START; case SDLK_BACKSPACE: return B_SELECT;
    case SDLK_ESCAPE: running = 0; return -1;
    }
    return -1;
}

static int cbutton_to_btn(int cb)
{
    switch (cb) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return B_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return B_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return B_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return B_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return swap_label(B_A);
    case SDL_CONTROLLER_BUTTON_B: return swap_label(B_B);
    case SDL_CONTROLLER_BUTTON_X: return swap_label(B_X);
    case SDL_CONTROLLER_BUTTON_Y: return swap_label(B_Y);
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return B_L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return B_R1;
    case SDL_CONTROLLER_BUTTON_START: return B_START;
    case SDL_CONTROLLER_BUTTON_BACK: return B_SELECT;
    case SDL_CONTROLLER_BUTTON_GUIDE: return B_MENU;
    }
    return -1;
}

static void trigger(int b, int value)
{
    if (value > 16000 && !held[b]) press(b);
    else if (value < 8000 && held[b]) release(b);
}

/* ---------- main ---------- */

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    setvbuf(stdout, NULL, _IOLBF, 0);

    printf("Conductor v1\n");
    load_config();
    load_state();
    printf("channels: %d %d %d %d %d %d\n", channel[0], channel[1], channel[2], channel[3], channel[4], channel[5]);
    midi_diagnostics();
    midi_set_quiet(1);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    perf0 = SDL_GetPerformanceCounter();
    mtx = SDL_CreateMutex();
    SDL_GameControllerAddMappingsFromFile("gamecontrollerdb.txt");

    SDL_Window *win = SDL_CreateWindow("Conductor", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                       1024, 768, SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) win = SDL_CreateWindow("Conductor", 0, 0, 1024, 768, 0);
    if (!win) { printf("window failed: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) { printf("renderer failed: %s\n", SDL_GetError()); return 1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCN_W, SCN_H);

    SDL_GameController *pad = NULL;
    SDL_Joystick *joy = NULL;
    printf("joysticks: %d\n", SDL_NumJoysticks());
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        printf("  %d: %s (mapped: %s)\n", i, SDL_JoystickNameForIndex(i), SDL_IsGameController(i) ? "yes" : "no");
        if (!pad && !joy) {
            if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
            else joy = SDL_JoystickOpen(i);
        }
    }

    composer_init((unsigned)SDL_GetPerformanceCounter() ^ 0x9E3779B9u, emit, NULL);
    composer_set_concert(s_concert);
    composer_set_voices(s_voices);
    composer_set_density(s_density);
    try_connect();
    composer_select(s_programme, clock_now());
    scene_init();
    say("%s", composer_name(s_programme));

    SDL_Thread *th = SDL_CreateThread(timing_thread, "timing", NULL);

    uint32_t *fb = malloc(SCN_W * SCN_H * 4);
    double last = clock_now(), rescan = 2.0, last_prog = -1;
    unsigned char inbuf[64];
    ComposerView view;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: running = 0; break;
            case SDL_KEYDOWN: if (!e.key.repeat) press(key_to_btn(e.key.keysym.sym)); break;
            case SDL_KEYUP: release(key_to_btn(e.key.keysym.sym)); break;
            case SDL_CONTROLLERBUTTONDOWN: press(cbutton_to_btn(e.cbutton.button)); break;
            case SDL_CONTROLLERBUTTONUP: release(cbutton_to_btn(e.cbutton.button)); break;
            case SDL_CONTROLLERAXISMOTION:
                if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) trigger(B_L2, e.caxis.value);
                if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) trigger(B_R2, e.caxis.value);
                break;
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP:
                if (pad) break;
                if (e.type == SDL_JOYBUTTONDOWN) printf("raw button %d down\n", e.jbutton.button);
                for (int b = 0; b < B_COUNT; b++)
                    if (raw_btn[b] == e.jbutton.button) {
                        if (e.type == SDL_JOYBUTTONDOWN) press(b); else release(b);
                    }
                break;
            case SDL_JOYHATMOTION:
                if (pad) break;
                {
                    Uint8 v = e.jhat.value;
                    int want[4] = { !!(v & SDL_HAT_UP), !!(v & SDL_HAT_DOWN), !!(v & SDL_HAT_LEFT), !!(v & SDL_HAT_RIGHT) };
                    for (int i = 0; i < 4; i++) {
                        if (want[i] && !held[B_UP + i]) press(B_UP + i);
                        if (!want[i] && held[B_UP + i]) release(B_UP + i);
                    }
                }
                break;
            case SDL_JOYAXISMOTION:
                if (pad) break;
                if (e.jaxis.axis == raw_l2_axis) trigger(B_L2, e.jaxis.value);
                if (e.jaxis.axis == raw_r2_axis) trigger(B_R2, e.jaxis.value);
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!pad) { pad = SDL_GameControllerOpen(e.cdevice.which); if (pad && joy) { SDL_JoystickClose(joy); joy = NULL; } }
                break;
            }
        }

        double now = clock_now(), dt = now - last;
        last = now;
        if (toast_t > 0) toast_t -= (float)dt;

        SDL_LockMutex(mtx);
        if (!midi_is_open()) {
            rescan -= dt;
            if (rescan <= 0) { rescan = 2.0; try_connect(); }
        } else {
            midi_read(inbuf, sizeof(inbuf));   /* drain anything the FM-1 sends back */
        }
        composer_view(&view);
        int connected = midi_is_open();
        SDL_UnlockMutex(mtx);

        if (view.programme_index != last_prog) {
            if (last_prog >= 0) say("%s", view.programme);
            printf("programme: %s (%s %s)\n", view.programme, view.key, view.mode);
            last_prog = view.programme_index;
            for (int i = 0; i < NSECT && !view.used[selected]; i++) selected = (selected + 1) % NSECT;
            save_state(&view);
        }

        float ta = toast_t > 0.6f ? 1.f : (toast_t > 0 ? toast_t / 0.6f : 0);
        scene_draw(fb, &view, now, dt, selected, connected, toast, ta);
        SDL_UpdateTexture(tex, NULL, fb, SCN_W * 4);
        int w, h; SDL_GetRendererOutputSize(ren, &w, &h);
        SDL_Rect dst;
        if (w * 3 > h * 4) { dst.h = h; dst.w = h * 4 / 3; } else { dst.w = w; dst.h = w * 3 / 4; }
        dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, &dst);
        SDL_RenderPresent(ren);

        double spent = clock_now() - now;
        if (spent < 0.033) SDL_Delay((Uint32)((0.033 - spent) * 1000));
    }

    running = 0;
    SDL_WaitThread(th, NULL);
    SDL_LockMutex(mtx);
    composer_view(&view);
    save_state(&view);
    composer_all_off();
    midi_all_off();   /* never leave notes hanging on the FM-1 */
    midi_close();
    SDL_UnlockMutex(mtx);

    free(fb);
    if (pad) SDL_GameControllerClose(pad);
    if (joy) SDL_JoystickClose(joy);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    printf("bye\n");
    return 0;
}
