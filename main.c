#include <SDL2/SDL.h>
#include <math.h>
#include <nes/emulator.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SCALE 3
#define WIDTH 256
#define HEIGHT 240

#define AUDIO_RATE 48000
#define AUDIO_CHANNELS 1
#define AUDIO_SAMPLES 512
#define AUDIO_BUFFER_SIZE 16384
#define AUDIO_BUFFER_MASK (AUDIO_BUFFER_SIZE - 1)

#define MAX_CONTROLLERS 2
#define AXIS_DEADZONE 16000

typedef enum {
  INPUT_A,
  INPUT_B,
  INPUT_SELECT,
  INPUT_START,
  INPUT_UP,
  INPUT_DOWN,
  INPUT_LEFT,
  INPUT_RIGHT,
  INPUT_COUNT
} InputButton;

typedef struct {
  SDL_GameController *handle;
  SDL_JoystickID      instance_id;
  bool                buttons[INPUT_COUNT];
} Controller;

typedef struct {
  SDL_Scancode key;
  u8           player;
  InputButton  button;
} KeyboardMapping;

static SDL_Window       *window;
static SDL_Renderer     *renderer;
static SDL_Texture      *texture;
static SDL_mutex        *frame_mutex;
static SDL_AudioDeviceID audio_device;
static SDL_Thread       *emulation_thread;

static u32   frame_data[WIDTH * HEIGHT];
static float audio_buffer[AUDIO_BUFFER_SIZE];

static atomic_uint audio_read;
static atomic_uint audio_write;
static atomic_bool running = true;
static atomic_bool paused  = false;

static Uint64 emulation_frame_deadline;
static Uint64 emulation_frame_duration;

static bool renderer_vsync;

static Controller controllers[MAX_CONTROLLERS];
static unsigned   controller_count;

static const NesButton nes_buttons[INPUT_COUNT] = {
  BTN_A, BTN_B, BTN_SELECT, BTN_START, BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT
};

static const KeyboardMapping keyboard_mapping[] = {
  {SDL_SCANCODE_Q,     0, INPUT_A     },
  {SDL_SCANCODE_W,     0, INPUT_B     },
  {SDL_SCANCODE_I,     0, INPUT_SELECT},
  {SDL_SCANCODE_O,     0, INPUT_START },
  {SDL_SCANCODE_UP,    0, INPUT_UP    },
  {SDL_SCANCODE_DOWN,  0, INPUT_DOWN  },
  {SDL_SCANCODE_LEFT,  0, INPUT_LEFT  },
  {SDL_SCANCODE_RIGHT, 0, INPUT_RIGHT },

  {SDL_SCANCODE_A,     1, INPUT_A     },
  {SDL_SCANCODE_S,     1, INPUT_B     },
  {SDL_SCANCODE_J,     1, INPUT_SELECT},
  {SDL_SCANCODE_K,     1, INPUT_START },
  {SDL_SCANCODE_F,     1, INPUT_UP    },
  {SDL_SCANCODE_V,     1, INPUT_DOWN  },
  {SDL_SCANCODE_C,     1, INPUT_LEFT  },
  {SDL_SCANCODE_B,     1, INPUT_RIGHT }
};

static void on_audio(f64 sample) {
  if (!isfinite(sample))
    return;

  unsigned write = atomic_load_explicit(&audio_write, memory_order_relaxed);
  unsigned read  = atomic_load_explicit(&audio_read, memory_order_acquire);

  if (write - read >= AUDIO_BUFFER_SIZE)
    return;

  audio_buffer[write & AUDIO_BUFFER_MASK] = (float)sample;
  atomic_store_explicit(&audio_write, write + 1, memory_order_release);
}

static void play_pause_beep(void) {
  const float frequency = 660.0f;
  const float duration  = 0.1f;
  const float amplitude = 0.18f;

  unsigned samples = (unsigned)(AUDIO_RATE * duration);

  for (unsigned i = 0; i < samples; i++) {
    float t        = (float)i / AUDIO_RATE;
    float envelope = 1.0f - (float)i / samples;

    on_audio(amplitude * envelope * sinf(2.0f * (float)M_PI * frequency * t));
  }
}

static void play_resume_beep(void) {
  const float frequency = 880.0f;
  const float duration  = 0.1f;
  const float amplitude = 0.18f;

  unsigned samples = (unsigned)(AUDIO_RATE * duration);

  for (unsigned i = 0; i < samples; i++) {
    float t        = (float)i / AUDIO_RATE;
    float envelope = 1.0f - (float)i / samples;

    on_audio(amplitude * envelope * sinf(2.0f * (float)M_PI * frequency * t));
  }
}

static void audio_callback(void *userdata, Uint8 *stream, int length) {
  (void)userdata;

  unsigned count = (unsigned)length / sizeof(float);
  memset(stream, 0, (size_t)length);

  unsigned read  = atomic_load_explicit(&audio_read, memory_order_relaxed);
  unsigned write = atomic_load_explicit(&audio_write, memory_order_acquire);

  float *output = (float *)stream;

  for (unsigned i = 0; i < count && read != write; i++, read++) {
    output[i] = audio_buffer[read & AUDIO_BUFFER_MASK];
  }

  atomic_store_explicit(&audio_read, read, memory_order_release);
}

static void pace_emulation(void) {
  if (!emulation_frame_duration)
    return;

  Uint64 now = SDL_GetPerformanceCounter();

  if (!emulation_frame_deadline) {
    emulation_frame_deadline = now + emulation_frame_duration;
  } else {
    emulation_frame_deadline += emulation_frame_duration;
  }

  if (now > emulation_frame_deadline + emulation_frame_duration * 2) {
    emulation_frame_deadline = now + emulation_frame_duration;
  }

  Uint64 frequency = SDL_GetPerformanceFrequency();

  while (now < emulation_frame_deadline) {
    Uint64 remaining    = emulation_frame_deadline - now;
    Uint64 remaining_ms = remaining * 1000 / frequency;

    if (remaining_ms > 1) {
      SDL_Delay((Uint32)(remaining_ms - 1));
    }

    now = SDL_GetPerformanceCounter();
  }
}

static void on_frame(framebuffer buffer) {
  SDL_LockMutex(frame_mutex);
  memcpy(frame_data, buffer, sizeof(frame_data));
  SDL_UnlockMutex(frame_mutex);

  pace_emulation();
}

static int emulate(void *data) {
  NesEmulator *emulator = data;

  while (atomic_load_explicit(&running, memory_order_relaxed)) {
    if (atomic_load(&paused)) {
      continue;
    }

    NesEmulator_clock(emulator);

    if (NesEmulator_is_jammed(emulator)) {
      running = false;
    }
  }

  return 0;
}

static bool keyboard_button_state(unsigned player, InputButton button) {
  int          key_count = 0;
  const Uint8 *keys      = SDL_GetKeyboardState(&key_count);

  for (unsigned i = 0;
       i < sizeof(keyboard_mapping) / sizeof(keyboard_mapping[0]);
       i++) {
    const KeyboardMapping *mapping = &keyboard_mapping[i];

    if (
      mapping->player == player && mapping->button == button &&
      mapping->key >= 0 && mapping->key < key_count && keys[mapping->key]
    ) {
      return true;
    }
  }

  return false;
}

static void synchronize_inputs(NesEmulator *emulator) {
  for (unsigned player = 0; player < 2; player++) {
    for (unsigned button = 0; button < INPUT_COUNT; button++) {
      bool pressed = false;

      if (player < controller_count) {
        pressed |= controllers[player].buttons[button];
      }

      bool keyboard_enabled =
        controller_count == 0 || (controller_count == 1 && player == 1);

      if (keyboard_enabled) {
        pressed |= keyboard_button_state(player, (InputButton)button);
      }

      NesEmulator_set_button_state(
        emulator, player == 1, nes_buttons[button], pressed
      );
    }
  }
}

static void update_controller_state(unsigned index) {
  if (index >= controller_count)
    return;

  Controller         *controller = &controllers[index];
  SDL_GameController *handle     = controller->handle;

  if (!SDL_GameControllerGetAttached(handle))
    return;

  controller->buttons[INPUT_A] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_A);

  controller->buttons[INPUT_B] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_B);

  controller->buttons[INPUT_SELECT] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_BACK);

  controller->buttons[INPUT_START] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_START);

  Sint16 left_x = SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_LEFTX);
  Sint16 left_y = SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_LEFTY);
  Sint16 right_x =
    SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_RIGHTX);
  Sint16 right_y =
    SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_RIGHTY);

  controller->buttons[INPUT_UP] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_DPAD_UP) ||
    left_y < -AXIS_DEADZONE || right_y < -AXIS_DEADZONE;

  controller->buttons[INPUT_DOWN] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_DPAD_DOWN) ||
    left_y > AXIS_DEADZONE || right_y > AXIS_DEADZONE;

  controller->buttons[INPUT_LEFT] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_DPAD_LEFT) ||
    left_x < -AXIS_DEADZONE || right_x < -AXIS_DEADZONE;

  controller->buttons[INPUT_RIGHT] =
    SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ||
    left_x > AXIS_DEADZONE || right_x > AXIS_DEADZONE;
}

static void close_controllers(void) {
  for (unsigned i = 0; i < controller_count; i++) {
    if (controllers[i].handle) {
      SDL_GameControllerClose(controllers[i].handle);
    }

    memset(&controllers[i], 0, sizeof(Controller));
  }

  controller_count = 0;
}

static void initialize_controllers(NesEmulator *emulator) {
  close_controllers();

  int joystick_count = SDL_NumJoysticks();

  for (int i = 0; i < joystick_count && controller_count < MAX_CONTROLLERS;
       i++) {
    if (!SDL_IsGameController(i))
      continue;

    SDL_GameController *handle = SDL_GameControllerOpen(i);

    if (!handle) {
      fprintf(stderr, "Controller initialization failed: %s\n", SDL_GetError());
      continue;
    }

    SDL_Joystick  *joystick    = SDL_GameControllerGetJoystick(handle);
    SDL_JoystickID instance_id = SDL_JoystickInstanceID(joystick);

    if (instance_id < 0) {
      SDL_GameControllerClose(handle);
      continue;
    }

    Controller *controller = &controllers[controller_count];

    controller->handle      = handle;
    controller->instance_id = instance_id;

    SDL_GameControllerUpdate();
    update_controller_state(controller_count);

    printf(
      "Controller %u connected: %s\n",
      controller_count + 1,
      SDL_GameControllerName(handle)
    );

    controller_count++;
  }

  printf(
    "Input configuration: %u controller(s), keyboard %s\n",
    controller_count,
    controller_count == 0   ? "P1 + P2"
    : controller_count == 1 ? "P2 only"
                            : "disabled"
  );

  synchronize_inputs(emulator);
}

static void
handle_controller_event(NesEmulator *emulator, const SDL_Event *event) {
  switch (event->type) {
    case SDL_CONTROLLERDEVICEADDED:
    case SDL_CONTROLLERDEVICEREMOVED:
      initialize_controllers(emulator);
      break;

    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
    case SDL_CONTROLLERAXISMOTION:
      for (unsigned i = 0; i < controller_count; i++) {
        if (
          controllers[i].instance_id == event->cdevice.which ||
          controllers[i].instance_id == event->cbutton.which ||
          controllers[i].instance_id == event->caxis.which
        ) {
          update_controller_state(i);
          synchronize_inputs(emulator);
          break;
        }
      }
      break;

    default:
      break;
  }
}

static bool initialize_audio(void) {
  SDL_AudioSpec desired  = {0};
  SDL_AudioSpec obtained = {0};

  desired.freq     = AUDIO_RATE;
  desired.format   = AUDIO_F32SYS;
  desired.channels = AUDIO_CHANNELS;
  desired.samples  = AUDIO_SAMPLES;
  desired.callback = audio_callback;

  audio_device = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, 0);

  if (!audio_device) {
    fprintf(stderr, "Audio initialization failed: %s\n", SDL_GetError());
    return false;
  }

  if (
    obtained.freq != AUDIO_RATE || obtained.format != AUDIO_F32SYS ||
    obtained.channels != AUDIO_CHANNELS
  ) {
    fprintf(stderr, "Unsupported audio device format\n");
    return false;
  }

  atomic_store(&audio_read, 0);
  atomic_store(&audio_write, 0);

  return true;
}

static bool initialize_video(void) {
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
    return false;
  }

  renderer = SDL_CreateRenderer(
    window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
  );

  if (!renderer)
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
  if (!renderer)
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);

  if (!renderer) {
    fprintf(stderr, "Renderer creation failed: %s\n", SDL_GetError());
    return false;
  }

  SDL_RendererInfo info;

  if (SDL_GetRendererInfo(renderer, &info) == 0) {
    renderer_vsync = (info.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
  }

  SDL_RenderSetLogicalSize(renderer, WIDTH, HEIGHT);
  SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);

  texture = SDL_CreateTexture(
    renderer,
    SDL_PIXELFORMAT_ARGB8888,
    SDL_TEXTUREACCESS_STREAMING,
    WIDTH,
    HEIGHT
  );

  if (!texture) {
    fprintf(stderr, "Texture creation failed: %s\n", SDL_GetError());
    return false;
  }

  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);

  frame_mutex = SDL_CreateMutex();

  if (!frame_mutex) {
    fprintf(stderr, "Mutex creation failed: %s\n", SDL_GetError());
    return false;
  }

  return true;
}

static void cleanup(NesEmulator *emulator) {
  atomic_store(&running, false);

  if (emulation_thread) {
    SDL_WaitThread(emulation_thread, NULL);
    emulation_thread = NULL;
  }

  if (audio_device) {
    SDL_PauseAudioDevice(audio_device, 1);
    SDL_CloseAudioDevice(audio_device);
    audio_device = 0;
  }

  close_controllers();

  if (emulator)
    NesEmulator_dump(emulator);

  if (frame_mutex) {
    SDL_DestroyMutex(frame_mutex);
    frame_mutex = NULL;
  }

  if (texture) {
    SDL_DestroyTexture(texture);
    texture = NULL;
  }

  if (renderer) {
    SDL_DestroyRenderer(renderer);
    renderer = NULL;
  }

  if (window) {
    SDL_DestroyWindow(window);
    window = NULL;
  }

  SDL_Quit();
}

int main(int argc, char **argv) {
  if (argc < 2 || argc > 3) {
    fprintf(stderr, "Usage: %s <rom.nes> [pal|ntsc|dendy]\n", argv[0]);
    return 1;
  }

  NesRegion forced_region = NTSC;
  bool      force_region  = false;

  if (argc == 3) {
    if (strcmp(argv[2], "pal") == 0) {
      forced_region = PAL;
    } else if (strcmp(argv[2], "ntsc") == 0) {
      forced_region = NTSC;
    } else if (strcmp(argv[2], "dendy") == 0) {
      forced_region = DENDY;
    } else {
      fprintf(
        stderr,
        "Error: Invalid region '%s'. Expected pal, ntsc, or dendy.\n",
        argv[2]
      );
      return 1;
    }
    force_region = true;
  }

  if (
    SDL_Init(
      SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS |
      SDL_INIT_GAMECONTROLLER
    ) != 0
  ) {
    fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
    return 1;
  }

  SDL_GameControllerEventState(SDL_ENABLE);

  if (!initialize_video()) {
    cleanup(NULL);
    return 1;
  }

  if (!initialize_audio()) {
    cleanup(NULL);
    return 1;
  }

  NesEmulator *emulator = NesEmulator_new(AUDIO_RATE, on_audio, on_frame);

  if (!emulator) {
    fprintf(stderr, "Emulator initialization failed\n");
    cleanup(NULL);
    return 1;
  }

  if (force_region) {
    NesEmulator_force_region(emulator, forced_region);
  }

  const char *error = NULL;
  NesEmulator_load_game_file(emulator, argv[1], &error);

  if (error) {
    fprintf(stderr, "ROM loading failed: %s\n", error);
    cleanup(emulator);
    return 1;
  }

  if (!isfinite(emulator->FRAME_RATE) || emulator->FRAME_RATE <= 0.0) {
    fprintf(stderr, "Invalid emulator frame rate\n");
    cleanup(emulator);
    return 1;
  }

  Uint64 frequency = SDL_GetPerformanceFrequency();

  emulation_frame_duration =
    (Uint64)((long double)frequency / (long double)emulator->FRAME_RATE);

  if (!emulation_frame_duration) {
    fprintf(stderr, "Invalid frame duration\n");
    cleanup(emulator);
    return 1;
  }

  initialize_controllers(emulator);

  emulation_thread = SDL_CreateThread(emulate, "NES Emulation", emulator);

  if (!emulation_thread) {
    fprintf(stderr, "Emulation thread creation failed: %s\n", SDL_GetError());
    cleanup(emulator);
    return 1;
  }

  SDL_PauseAudioDevice(audio_device, 0);

  printf(
    "NES Emulator\n"
    "ROM: %s\n"
    "Region frame rate: %.10f FPS\n"
    "Audio: %d Hz, %d-bit float, mono\n"
    "Renderer VSync: %s\n"
    "Mapper: %03x\n",
    argv[1],
    emulator->FRAME_RATE,
    AUDIO_RATE,
    32,
    renderer_vsync ? "Enabled" : "Disabled",
    NesEmulator_get_current_mapper(emulator)
  );

  SDL_Event event;

  while (atomic_load(&running)) {
    while (SDL_PollEvent(&event)) {
      switch (event.type) {
        case SDL_QUIT:
          atomic_store(&running, false);
          break;

        case SDL_KEYDOWN:
          if (!event.key.repeat && event.key.keysym.sym == SDLK_ESCAPE) {
            atomic_store(&running, false);
          }

          if (!event.key.repeat && event.key.keysym.sym == SDLK_RETURN) {
            atomic_store(&paused, !paused);

            if (atomic_load(&paused))
              play_pause_beep();
            else
              play_resume_beep();
          }
          break;

        case SDL_CONTROLLERDEVICEADDED:
        case SDL_CONTROLLERDEVICEREMOVED:
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERAXISMOTION:
          handle_controller_event(emulator, &event);
          break;

        default:
          break;
      }
    }

    SDL_GameControllerUpdate();
    synchronize_inputs(emulator);

    SDL_LockMutex(frame_mutex);
    SDL_UpdateTexture(texture, NULL, frame_data, WIDTH * sizeof(u32));
    SDL_UnlockMutex(frame_mutex);

    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);

    if (!renderer_vsync)
      SDL_Delay(1);
  }

  cleanup(emulator);
  return 0;
}
