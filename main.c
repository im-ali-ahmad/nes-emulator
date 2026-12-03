
#include "emulator.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

#define SCALE 3
#define WIDTH 256
#define HEIGHT 240

static SDL_Window   *window;
static SDL_Renderer *renderer;
static SDL_Texture  *texture;
static SDL_mutex    *frame_mutex;

static u32    frame_data[61440];
static bool   running = true;
static Uint64 emulation_frame_deadline;
static Uint64 emulation_frame_duration;

static void on_audio(f64 sample) {
  (void)sample;
}

static void pace_emulation(void) {
  Uint64 frequency = SDL_GetPerformanceFrequency();
  Uint64 now       = SDL_GetPerformanceCounter();

  if (!emulation_frame_duration) {
    emulation_frame_duration = frequency / 60;
  }

  if (!emulation_frame_deadline) {
    emulation_frame_deadline = now;
    return;
  }

  Uint64 deadline = emulation_frame_deadline + emulation_frame_duration;
  while (now < deadline) {
    Uint64 remaining_ms = (deadline - now) * 1000 / frequency;
    if (remaining_ms > 1) {
      SDL_Delay((Uint32)(remaining_ms - 1));
    }
    now = SDL_GetPerformanceCounter();
  }

  emulation_frame_deadline = now;
}

static void on_frame(framebuffer buffer) {
  SDL_LockMutex(frame_mutex);
  memcpy(frame_data, buffer, sizeof(frame_data));
  SDL_UnlockMutex(frame_mutex);
  pace_emulation();
}

static int emulate(void *data) {
  NesEmulator *emulator = data;
  while (running) {
    NesEmulator_run(emulator);
  }
  return 0;
}

static void set_key(NesEmulator *emulator, SDL_Keycode key, bool state) {
  NesButton button;

  switch (key) {
    case SDLK_z:
    case SDLK_j:
      button = BTN_A;
      break;

    case SDLK_x:
    case SDLK_k:
      button = BTN_B;
      break;

    case SDLK_BACKSPACE:
      button = BTN_SELECT;
      break;

    case SDLK_RETURN:
      button = BTN_START;
      break;

    case SDLK_UP:
      button = BTN_UP;
      break;

    case SDLK_DOWN:
      button = BTN_DOWN;
      break;

    case SDLK_LEFT:
      button = BTN_LEFT;
      break;

    case SDLK_RIGHT:
      button = BTN_RIGHT;
      break;

    default:
      return;
  }

  NesEmulator_set_button_state(emulator, false, button, state);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s <rom.nes>\n", argv[0]);
    return 1;
  }

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0) {
    fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
    return 1;
  }

  window = SDL_CreateWindow(
    "NES Emulator",
    SDL_WINDOWPOS_CENTERED,
    SDL_WINDOWPOS_CENTERED,
    WIDTH * SCALE,
    HEIGHT * SCALE,
    SDL_WINDOW_RESIZABLE
  );

  if (!window) {
    fprintf(stderr, "Window creation failed: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }

  renderer = SDL_CreateRenderer(
    window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
  );

  if (!renderer) {
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
  }

  if (!renderer) {
    fprintf(stderr, "Renderer creation failed: %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  texture = SDL_CreateTexture(
    renderer,
    SDL_PIXELFORMAT_ARGB8888,
    SDL_TEXTUREACCESS_STREAMING,
    WIDTH,
    HEIGHT
  );

  if (!texture) {
    fprintf(stderr, "Texture creation failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  frame_mutex = SDL_CreateMutex();

  if (!frame_mutex) {
    fprintf(stderr, "Mutex creation failed: %s\n", SDL_GetError());
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  NesEmulator *emulator = NesEmulator_new(44100, on_audio, on_frame);

  if (!emulator) {
    fprintf(stderr, "Emulator initialization failed\n");
    SDL_DestroyMutex(frame_mutex);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  const char *error = NULL;

  NesEmulator_load_game_file(emulator, argv[1], &error);

  if (error) {
    fprintf(stderr, "ROM loading failed: %s\n", error);
    NesEmulator_dump(emulator);
    SDL_DestroyMutex(frame_mutex);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  SDL_Thread *thread = SDL_CreateThread(emulate, "NES Emulation", emulator);

  if (!thread) {
    fprintf(stderr, "Emulation thread creation failed: %s\n", SDL_GetError());
    NesEmulator_dump(emulator);
    SDL_DestroyMutex(frame_mutex);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  SDL_Event    event;
  const Uint64 performance_frequency = SDL_GetPerformanceFrequency();
  const Uint64 frame_duration        = performance_frequency / 60;

  while (running) {
    Uint64 frame_start = SDL_GetPerformanceCounter();

    while (SDL_PollEvent(&event)) {
      switch (event.type) {
        case SDL_QUIT:
          running = false;
          break;

        case SDL_KEYDOWN:
          if (event.key.repeat) {
            break;
          }

          if (event.key.keysym.sym == SDLK_ESCAPE) {
            running = false;
          } else {
            set_key(emulator, event.key.keysym.sym, true);
          }
          break;

        case SDL_KEYUP:
          set_key(emulator, event.key.keysym.sym, false);
          break;

        default:
          break;
      }
    }

    SDL_LockMutex(frame_mutex);
    SDL_UpdateTexture(texture, NULL, frame_data, WIDTH * sizeof(u32));
    SDL_UnlockMutex(frame_mutex);

    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);

    Uint64 frame_deadline = frame_start + frame_duration;
    Uint64 now;
    while ((now = SDL_GetPerformanceCounter()) < frame_deadline) {
      Uint64 remaining_ms =
        (frame_deadline - now) * 1000 / performance_frequency;
      if (remaining_ms > 1) {
        SDL_Delay((Uint32)(remaining_ms - 1));
      }
    }
  }

  SDL_WaitThread(thread, NULL);

  NesEmulator_dump(emulator);

  SDL_DestroyMutex(frame_mutex);
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();

  return 0;
}