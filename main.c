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
#include "recorder.h"
#include "player.h"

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
static int s_programme = 0, s_concert = 1, s_voices = 8, s_bright = 2, s_record_all = 0;
static int s_xp = 0, s_weird = 5;
static double s_density = 0;

static int selected = S_SOLOIST;
enum { MODE_LIVE, MODE_REPLAY };
static volatile int mode = MODE_LIVE;
static int lib_open = 0, lib_sel = 0, lib_n = 0, replay_i = 0;
static LibItem lib[LIB_MAX];
static const char *lib_titles[LIB_MAX];
static int live_programme = 0;
static char toast[48];
static float toast_t;
static int select_start_combo;
static double select_down_t = -1;
static int help_on;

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
        else if (!strcmp(k, "brightness")) s_bright = (int)d;
        else if (!strcmp(k, "record_all")) s_record_all = (int)d;
        else if (!strcmp(k, "experimental")) s_xp = (int)d ? 1 : 0;
        else if (!strcmp(k, "weirdness")) s_weird = (int)d < 0 ? 0 : (int)d > 10 ? 10 : (int)d;
    }
    fclose(f);
}

static void save_state(const ComposerView *v)
{
    FILE *f = fopen("state.txt", "w");
    if (!f) return;
    fprintf(f, "programme %d\nconcert %d\nvoices %d\ndensity %.2f\nbrightness %d\nrecord_all %d\nexperimental %d\nweirdness %d\n",
            v->programme_index, v->concert, s_voices, v->density, s_bright, s_record_all, s_xp, s_weird);
    fclose(f);
}

/* ---------- MIDI out (called by the composer, with mtx held) ---------- */

static void emit(void *ud, int on, int sec, int note, int vel)
{
    (void)ud;
    if (mode == MODE_LIVE) recorder_note(on, sec, note, vel, composer_event_time());
    if (!midi_is_open()) return;
    if (on) midi_note_on(channel[sec], note, vel);
    else midi_note_off(channel[sec], note);
}

static void on_mark(void *ud, int kind, const char *text, double t) { (void)ud; recorder_mark(kind, text, t); }

static void stop_replay(int resume)
{
    player_stop();
    mode = MODE_LIVE;
    if (resume) composer_select(live_programme, clock_now());
}

static int start_replay(int i)
{
    char path[200];
    snprintf(path, sizeof(path), "kept/%s", lib[i].file);
    if (mode == MODE_LIVE) {
        ComposerView v; composer_view(&v);
        live_programme = v.programme_index;
        composer_all_off();
        recorder_finish(clock_now());
    } else player_stop();
    if (!player_load(path, channel)) { say("couldn't open that piece"); stop_replay(1); return 0; }
    mode = MODE_REPLAY;
    replay_i = i;
    player_start(clock_now() + 0.3);
    say("%s", lib[i].title);
    return 1;
}

static int timing_thread(void *ud)
{
    (void)ud;
    while (running) {
        SDL_LockMutex(mtx);
        if (mode == MODE_REPLAY) {
            if (!player_update(clock_now())) { stop_replay(1); say("end of the kept piece"); }
        } else composer_update(clock_now());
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
    if (b == B_SELECT) select_down_t = clock_now();
    if (b != B_SELECT && held[B_SELECT]) select_down_t = -1;   /* a combo, not the help */
    double now = clock_now();
    if (b == B_MENU || (held[B_SELECT] && (b == B_UP || b == B_DOWN))) {
        if (b == B_MENU) s_bright = (s_bright + 1) % 5;
        else s_bright += b == B_UP ? 1 : -1;
        if (s_bright < 0) s_bright = 0;
        if (s_bright > 4) s_bright = 4;
        scene_set_brightness(s_bright);
        if (held[B_SELECT]) select_start_combo = 1;   /* don't change key on release */
        say("brightness %d", s_bright);
        return;
    }
    if (held[B_SELECT] && b == B_R1) {   /* experimental mode on/off */
        select_start_combo = 1;
        SDL_LockMutex(mtx);
        s_xp = !s_xp;
        composer_set_experimental(s_xp);
        /* a fresh experimental piece of this programme, after the notes ring out;
           its seed is shown when it begins */
        if (s_xp && mode == MODE_LIVE && !composer_paused()) composer_restart(now);
        ComposerView sv; composer_view(&sv); save_state(&sv);
        SDL_UnlockMutex(mtx);
        say(s_xp ? "experimental on" : "experimental off");
        return;
    }
    if (held[B_SELECT] && (b == B_LEFT || b == B_RIGHT)) {   /* weirdness */
        select_start_combo = 1;
        if (!s_xp) { say("select+r1 for experimental"); return; }
        s_weird += b == B_RIGHT ? 1 : -1;
        if (s_weird < 0) s_weird = 0;
        if (s_weird > 10) s_weird = 10;
        SDL_LockMutex(mtx);
        composer_set_weird(s_weird);
        ComposerView sv; composer_view(&sv); save_state(&sv);   /* kept even if the Brick is switched off */
        SDL_UnlockMutex(mtx);
        say("weirdness %d", s_weird);
        return;
    }
    if (held[B_SELECT] && b == B_B) {   /* concert mode on/off */
        select_start_combo = 1;
        SDL_LockMutex(mtx);
        s_concert = !s_concert; composer_set_concert(s_concert);
        SDL_UnlockMutex(mtx);
        say(s_concert ? "concert mode" : "stay on this programme");
        return;
    }
    if (held[B_SELECT] && (b == B_A || b == B_Y || b == B_X)) {
        select_start_combo = 1;   /* don't change key when Select is released */
        SDL_LockMutex(mtx);
        if (b == B_A) {
            if (mode != MODE_LIVE) say("this piece is already kept");
            else if (recorder_is_kept()) say("already keeping this piece");
            else {
                recorder_keep();
                RecPiece *p = recorder_snapshot(now);
                SDL_UnlockMutex(mtx);
                if (p) { recorder_write(p); recorder_free(p); }
                say("keeping this piece");
                return;
            }
        } else if (b == B_Y) {
            s_record_all = !s_record_all;
            recorder_set_all(s_record_all);
            say(s_record_all ? "recording every piece" : "recording off");
        } else {
            lib_n = player_list("kept", lib, LIB_MAX);
            for (int i = 0; i < lib_n; i++) lib_titles[i] = lib[i].title;
            lib_sel = 0; lib_open = 1;
        }
        SDL_UnlockMutex(mtx);
        return;
    }
    if (lib_open) {
        if (b == B_UP && lib_sel > 0) lib_sel--;
        else if (b == B_DOWN && lib_sel < lib_n - 1) lib_sel++;
        else if (b == B_A && lib_n > 0) { SDL_LockMutex(mtx); if (start_replay(lib_sel)) lib_open = 0; SDL_UnlockMutex(mtx); }
        else if (b == B_B || b == B_X) lib_open = 0;
        return;
    }
    if (mode == MODE_REPLAY) {
        SDL_LockMutex(mtx);
        if (b == B_B) { stop_replay(1); say("back to live"); }
        else if (b == B_START) {
            stop_replay(0);
            midi_panic(channel, NSECT);
            composer_pause(1, now);
            toast[0] = 0;
        }
        else if (b == B_X && lib_n > 0) start_replay((replay_i + 1) % lib_n);
        SDL_UnlockMutex(mtx);
        return;
    }
    SDL_LockMutex(mtx);
    switch (b) {
    case B_LEFT: case B_UP:    selected = next_used(selected, -1); say("%s", SECTION_NAMES[selected]); break;
    case B_RIGHT: case B_DOWN: selected = next_used(selected, 1);  say("%s", SECTION_NAMES[selected]); break;
    case B_A:
        if (composer_paused()) { composer_pause(0, now); say("resume"); break; }
        composer_cue(selected, now); say("cue: %s", SECTION_NAMES[selected]); break;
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
    case B_START:   /* fermata: stop every note now, press again to carry on */
        if (composer_paused()) { composer_pause(0, now); say("resume"); }
        else {
            composer_pause(1, now);
            midi_panic(channel, NSECT);
            recorder_finish(now);   /* a recording or kept piece ends here */
            toast[0] = 0;
        }
        break;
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
    if (b == B_SELECT && !select_start_combo && mode == MODE_LIVE && !lib_open) { composer_new_key(clock_now()); say("new key"); }
    if (b == B_SELECT) { select_start_combo = 0; select_down_t = -1; help_on = 0; }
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

    printf("Conductor v5\n");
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
    recorder_init(".", channel);
    recorder_set_all(s_record_all);
    composer_set_marker(on_mark, NULL);
    player_set_emit(emit, NULL);
    composer_set_concert(s_concert);
    composer_set_voices(s_voices);
    composer_set_density(s_density);
    composer_set_experimental(s_xp);
    composer_set_weird(s_weird);
    scene_set_brightness(s_bright);
    scene_set_channels(channel);
    try_connect();
    composer_select(s_programme, clock_now());
    scene_init();
    if (s_xp) say("%.24s  seed %u", composer_name(s_programme), composer_seed());
    else say("%s", composer_name(s_programme));

    SDL_Thread *th = SDL_CreateThread(timing_thread, "timing", NULL);

    uint32_t *fb = malloc(SCN_W * SCN_H * 4);
    double last = clock_now(), rescan = 2.0, last_prog = -1;
    unsigned last_seed = 0;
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
        if (mode == MODE_REPLAY) player_view(&view); else composer_view(&view);
        int connected = midi_is_open();
        int kept = mode == MODE_LIVE && recorder_is_kept();
        RecPiece *done = recorder_take();
        SDL_UnlockMutex(mtx);
        if (done) {   /* write finished pieces outside the lock so the music never waits */
            const char *f = recorder_write(done);
            recorder_free(done);
            if (f) { const char *slash = strrchr(f, '/'); say("saved %.40s", slash ? slash + 1 : f); }
        }
        scene_set_badges(kept, s_record_all, mode == MODE_REPLAY);
        scene_set_library(lib_open, lib_titles, lib_n, lib_sel);
        if (held[B_SELECT] && select_down_t >= 0 && now - select_down_t > 0.8 && !help_on) {
            help_on = 1;
            select_start_combo = 1;   /* releasing Select won't change the key */
        }
        scene_set_help(help_on);

        if (mode == MODE_LIVE && view.programme_index != last_prog) {
            if (last_prog >= 0) {
                if (view.experimental && view.seed) say("%.24s  seed %u", view.programme, view.seed);
                else say("%s", view.programme);
            }
            printf("programme: %s (%s %s)\n", view.programme, view.key, view.mode);
            last_prog = view.programme_index;
            for (int i = 0; i < NSECT && !view.used[selected]; i++) selected = (selected + 1) % NSECT;
            save_state(&view);
        } else if (mode == MODE_LIVE && view.seed && view.seed != last_seed) {
            say("experimental  seed %u", view.seed);   /* a fresh experimental piece of the same programme */
        }
        if (mode == MODE_LIVE) last_seed = view.seed;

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
    if (mode == MODE_REPLAY) player_stop();
    composer_view(&view);   /* the live programme and settings, even after a replay */
    save_state(&view);
    composer_all_off();
    recorder_finish(clock_now());
    midi_panic(channel, NSECT);   /* never leave notes hanging on the FM-1 */
    midi_close();
    SDL_UnlockMutex(mtx);
    for (RecPiece *p; (p = recorder_take()); ) { recorder_write(p); recorder_free(p); }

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
