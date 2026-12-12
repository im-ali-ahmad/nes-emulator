#include "apu.h"

#include <stdlib.h>
#include <string.h>

static const u8 LENGTH_TABLE[32] = {
  10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
  12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30,
};

static const u16 NOISE_PERIOD_NTSC[16] = {
  4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068
};

static const u16 NOISE_PERIOD_PAL[16] = {
  4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778
};

static const u16 DMC_PERIOD_NTSC[16] = {
  428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54
};

static const u16 DMC_PERIOD_PAL[16] = {
  398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50
};

static const u8 DUTY_TABLE[4][8] = {
  {0, 1, 0, 0, 0, 0, 0, 0},
  {0, 1, 1, 0, 0, 0, 0, 0},
  {0, 1, 1, 1, 1, 0, 0, 0},
  {1, 0, 0, 1, 1, 1, 1, 1}
};

static const u8 TRIANGLE_TABLE[32] = {
  15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5,  4,  3,  2,  1,  0,
  0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
};

static const private_NesAPU_FrameEvent FRAME_4_NTSC[] = {
  {7457,  NES_APU_FRAME_QUARTER                                         },
  {14913, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF                    },
  {22371, NES_APU_FRAME_QUARTER                                         },
  {29828, NES_APU_FRAME_IRQ                                             },
  {29829, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF | NES_APU_FRAME_IRQ},
  {29830, NES_APU_FRAME_IRQ                                             }
};

static const private_NesAPU_FrameEvent FRAME_5_NTSC[] = {
  {7457,  NES_APU_FRAME_QUARTER                     },
  {14913, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF},
  {22371, NES_APU_FRAME_QUARTER                     },
  {29829, 0                                         },
  {37281, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF}
};

static const private_NesAPU_FrameEvent FRAME_4_PAL[] = {
  {8313,  NES_APU_FRAME_QUARTER                                         },
  {16627, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF                    },
  {24939, NES_APU_FRAME_QUARTER                                         },
  {33252, NES_APU_FRAME_IRQ                                             },
  {33253, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF | NES_APU_FRAME_IRQ},
  {33254, NES_APU_FRAME_IRQ                                             }
};

static const private_NesAPU_FrameEvent FRAME_5_PAL[] = {
  {8313,  NES_APU_FRAME_QUARTER                     },
  {16627, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF},
  {24939, NES_APU_FRAME_QUARTER                     },
  {41565, NES_APU_FRAME_QUARTER | NES_APU_FRAME_HALF},
  {41566, 0                                         }
};

static void write_status(NesAPU *apu, u8 val);
static void write_frame_counter(NesAPU *apu, u8 val);
static void write_register(NesAPU *apu, u8 reg, u8 val);

static void clock_quarter_frame(NesAPU *apu);
static void clock_half_frame(NesAPU *apu);
static void clock_frame_counter(NesAPU *apu);

static void clock_pulse_timer(private_NesAPU_Pulse *pulse);
static void clock_triangle_timer(NesAPU *apu);
static void clock_noise_timer(NesAPU *apu);
static void clock_dmc_timer(NesAPU *apu);

static void clock_envelope(private_NesAPU_Envelope *envelope);
static void clock_sweep(private_NesAPU_Pulse *pulse, bool channel1);
static void clock_length_counter(private_NesAPU_LengthCounter *counter);
static void load_length_counter(private_NesAPU_LengthCounter *counter, u8 val);
static void apply_length_counter_writes(NesAPU *apu);
static void clock_linear_counter(private_NesAPU_Triangle *triangle);

static void clock_dmc_reader(NesAPU *apu);
static void clock_dmc_output(NesAPU *apu);
static void request_dmc_dma(NesAPU *apu);

static void update_mixer(NesAPU *apu);
static f64  mix_output(const private_NesAPU_Mixer *mixer);
static void clock_output_filter(NesAPU *apu);

static u8 pulse_output(const private_NesAPU_Pulse *pulse, bool channel1);
static u8 triangle_output(const private_NesAPU_Triangle *triangle);
static u8 noise_output(const private_NesAPU_Noise *noise);

static u16
pulse_target_period(const private_NesAPU_Pulse *pulse, bool channel1);

static bool pulse_muted(const private_NesAPU_Pulse *pulse, bool channel1);

static void set_envelope(private_NesAPU_Envelope *envelope, u8 val);

static u16 clamp_u16(u32 value) {
  return value > 0xFFFF ? 0xFFFF : (u16)value;
}

static const u16 *noise_period_table(NesRegion region) {
  return region == PAL ? NOISE_PERIOD_PAL : NOISE_PERIOD_NTSC;
}

static const u16 *dmc_period_table(NesRegion region) {
  return region == PAL ? DMC_PERIOD_PAL : DMC_PERIOD_NTSC;
}

static u8 find_period_index(u16 period, const u16 *old_table) {
  for (u8 i = 0; i < 16; i++) {
    if (old_table[i] == period) {
      return i;
    }
  }

  return 0;
}

static void configure_region(NesAPU *apu, NesRegion region) {
  bool pal = region == PAL;

  apu->region = region;

  switch (region) {
    case PAL:
      apu->timing.cpu_clock_hz = 1662607;
      break;
    case DENDY:
      apu->timing.cpu_clock_hz = 1773448;
      break;
    default:
      apu->timing.cpu_clock_hz = 1789773;
      break;
  }

  if (pal) {
    apu->timing.frame_4_step       = FRAME_4_PAL;
    apu->timing.frame_5_step       = FRAME_5_PAL;
    apu->timing.frame_4_step_count = 6;
    apu->timing.frame_5_step_count = 5;
  } else {
    apu->timing.frame_4_step       = FRAME_4_NTSC;
    apu->timing.frame_5_step       = FRAME_5_NTSC;
    apu->timing.frame_4_step_count = 6;
    apu->timing.frame_5_step_count = 5;
  }

  memcpy(
    apu->timing.noise_periods,
    noise_period_table(region),
    sizeof(apu->timing.noise_periods)
  );
  memcpy(
    apu->timing.dmc_periods,
    dmc_period_table(region),
    sizeof(apu->timing.dmc_periods)
  );
}

NesAPU *NesAPU_new(GlobalMemory *memory) {
  if (!memory) {
    return NULL;
  }

  NesAPU *apu = calloc(1, sizeof(*apu));

  if (!apu) {
    return NULL;
  }

  apu->memory = memory;
  apu->region = NTSC;

  NesAPU_reset(apu);

  return apu;
}

void NesAPU_change_region(NesAPU *apu, NesRegion region) {
  if (!apu) {
    return;
  }

  const u16 *old_noise = apu->timing.noise_periods;

  u8 noise_index = find_period_index(apu->noise.timer_period, old_noise);
  u8 dmc_index   = apu->dmc.rate_index;

  configure_region(apu, region);

  apu->noise.timer_period = apu->timing.noise_periods[noise_index];
  apu->dmc.timer_period   = apu->timing.dmc_periods[dmc_index] / 2;

  apu->frame_counter.cycle = 0;
}

static void reset_state(NesAPU *apu, bool preserve_phase) {
  if (!apu) {
    return;
  }

  GlobalMemory *memory = apu->memory;
  NesRegion     region = apu->region;
  bool          phase  = apu->even_cycle;

  memset(&apu->pulse1, 0, sizeof(apu->pulse1));
  memset(&apu->pulse2, 0, sizeof(apu->pulse2));
  memset(&apu->triangle, 0, sizeof(apu->triangle));
  memset(&apu->noise, 0, sizeof(apu->noise));
  memset(&apu->dmc, 0, sizeof(apu->dmc));
  memset(&apu->frame_counter, 0, sizeof(apu->frame_counter));
  memset(&apu->mixer, 0, sizeof(apu->mixer));

  apu->memory           = memory;
  apu->region           = region;
  apu->even_cycle       = preserve_phase ? phase : false;
  apu->apu_enabled      = true;
  apu->high_pass_input  = 0.0;
  apu->high_pass_output = 0.0;
  apu->low_pass_output  = 0.0;
  apu->audio_output     = 0.0;

  apu->frame_counter.mode = NES_APU_FRAME_4_STEP;

  apu->noise.shift_register = 1;

  apu->dmc.sample_buffer_empty = true;
  apu->dmc.silence             = true;
  apu->dmc.bits_remaining      = 8;
  apu->dmc.sample_address      = 0xC000;
  apu->dmc.sample_length       = 1;

  configure_region(apu, region);

  apu->noise.timer_period = apu->timing.noise_periods[0];
  apu->dmc.timer_period   = apu->timing.dmc_periods[0] / 2;
}

void NesAPU_soft_reset(NesAPU *apu) {
  reset_state(apu, true);
}

void NesAPU_reset(NesAPU *apu) {
  reset_state(apu, false);
}

void NesAPU_tick(NesAPU *apu) {
  if (!apu || !apu->apu_enabled) {
    return;
  }

  clock_frame_counter(apu);
  apply_length_counter_writes(apu);

  if (apu->even_cycle) {
    clock_pulse_timer(&apu->pulse1);
    clock_pulse_timer(&apu->pulse2);
    clock_noise_timer(apu);
    clock_dmc_timer(apu);
  }

  clock_triangle_timer(apu);
  clock_dmc_reader(apu);

  apu->even_cycle = !apu->even_cycle;

  update_mixer(apu);
  clock_output_filter(apu);
}

u8 NesAPU_read_status(NesAPU *apu) {
  if (!apu) {
    return 0;
  }

  u8 result = 0;

  if (apu->pulse1.length.value)
    result |= 0x01;
  if (apu->pulse2.length.value)
    result |= 0x02;
  if (apu->triangle.length.value)
    result |= 0x04;
  if (apu->noise.length.value)
    result |= 0x08;
  if (apu->dmc.bytes_remaining)
    result |= 0x10;
  if (apu->frame_counter.irq_pending)
    result |= 0x40;
  if (apu->dmc.irq_pending)
    result |= 0x80;

  apu->frame_counter.irq_pending = false;

  return result;
}

void NesAPU_write_status(NesAPU *apu, u8 val) {
  if (apu) {
    write_status(apu, val);
  }
}

void NesAPU_write_frame_counter(NesAPU *apu, u8 val) {
  if (apu) {
    write_frame_counter(apu, val);
  }
}

void NesAPU_write_register(NesAPU *apu, u8 reg, u8 val) {
  if (apu) {
    write_register(apu, reg, val);
  }
}

f64 NesAPU_generate_sample(NesAPU *apu) {
  return apu ? apu->audio_output : 0.0;
}

static void set_envelope(private_NesAPU_Envelope *envelope, u8 val) {
  envelope->loop            = (val & 0x20) != 0;
  envelope->constant_volume = (val & 0x10) != 0;
  envelope->volume          = val & 0x0F;
}

static void write_status(NesAPU *apu, u8 val) {
  apu->pulse1.enabled   = (val & 0x01) != 0;
  apu->pulse2.enabled   = (val & 0x02) != 0;
  apu->triangle.enabled = (val & 0x04) != 0;
  apu->noise.enabled    = (val & 0x08) != 0;
  apu->dmc.enabled      = (val & 0x10) != 0;

  if (!apu->pulse1.enabled) {
    apu->pulse1.length.value = 0;
  }

  if (!apu->pulse2.enabled) {
    apu->pulse2.length.value = 0;
  }

  if (!apu->triangle.enabled) {
    apu->triangle.length.value = 0;
  }

  if (!apu->noise.enabled) {
    apu->noise.length.value = 0;
  }

  if (!apu->dmc.enabled) {
    apu->dmc.bytes_remaining = 0;
    apu->dmc.dma_pending     = false;
    apu->dmc.dma_active      = false;
    apu->dmc.dma_ready       = false;
    apu->dmc.dma_delay       = 0;
  } else if (apu->dmc.bytes_remaining == 0) {
    apu->dmc.current_address = apu->dmc.sample_address;
    apu->dmc.bytes_remaining = apu->dmc.sample_length;
    if (
      apu->dmc.sample_buffer_empty && !apu->dmc.dma_pending &&
      !apu->dmc.dma_active && apu->dmc.dma_delay == 0
    ) {
      apu->dmc.dma_delay = apu->even_cycle ? 2 : 1;
    }
  }

  apu->dmc.irq_pending = false;
}

static void write_frame_counter(NesAPU *apu, u8 val) {
  private_NesAPU_FrameCounter *fc = &apu->frame_counter;

  fc->mode = (val & 0x80) ? NES_APU_FRAME_5_STEP : NES_APU_FRAME_4_STEP;

  fc->irq_inhibit = (val & 0x40) != 0;

  if (fc->irq_inhibit) {
    fc->irq_pending = false;
  }

  fc->reset_pending = true;
  fc->reset_delay   = apu->even_cycle ? 3 : 4;
}

static void write_register(NesAPU *apu, u8 reg, u8 val) {
  switch (reg) {
    case 0x00:
      set_envelope(&apu->pulse1.envelope, val);
      apu->pulse1.duty            = val >> 6;
      apu->pulse1.length.new_halt = (val & 0x20) != 0;
      break;

    case 0x01:
      apu->pulse1.sweep.enabled = (val & 0x80) != 0;
      apu->pulse1.sweep.period  = (val >> 4) & 7;
      apu->pulse1.sweep.negate  = (val & 0x08) != 0;
      apu->pulse1.sweep.shift   = val & 7;
      apu->pulse1.sweep.reload  = true;
      break;

    case 0x02:
      apu->pulse1.timer_period = (apu->pulse1.timer_period & 0x0700) | val;
      break;

    case 0x03:
      apu->pulse1.timer_period =
        (apu->pulse1.timer_period & 0x00FF) | ((u16)(val & 7) << 8);

      if (apu->pulse1.enabled) {
        load_length_counter(&apu->pulse1.length, val);
      }

      apu->pulse1.sequence       = 0;
      apu->pulse1.envelope.start = true;
      break;

    case 0x04:
      set_envelope(&apu->pulse2.envelope, val);
      apu->pulse2.duty            = val >> 6;
      apu->pulse2.length.new_halt = (val & 0x20) != 0;
      break;

    case 0x05:
      apu->pulse2.sweep.enabled = (val & 0x80) != 0;
      apu->pulse2.sweep.period  = (val >> 4) & 7;
      apu->pulse2.sweep.negate  = (val & 0x08) != 0;
      apu->pulse2.sweep.shift   = val & 7;
      apu->pulse2.sweep.reload  = true;
      break;

    case 0x06:
      apu->pulse2.timer_period = (apu->pulse2.timer_period & 0x0700) | val;
      break;

    case 0x07:
      apu->pulse2.timer_period =
        (apu->pulse2.timer_period & 0x00FF) | ((u16)(val & 7) << 8);

      if (apu->pulse2.enabled) {
        load_length_counter(&apu->pulse2.length, val);
      }

      apu->pulse2.sequence       = 0;
      apu->pulse2.envelope.start = true;
      break;

    case 0x08:
      apu->triangle.control             = (val & 0x80) != 0;
      apu->triangle.length.new_halt     = apu->triangle.control;
      apu->triangle.linear_reload_value = val & 0x7F;
      break;

    case 0x0A:
      apu->triangle.timer_period = (apu->triangle.timer_period & 0x0700) | val;
      break;

    case 0x0B:
      apu->triangle.timer_period =
        (apu->triangle.timer_period & 0x00FF) | ((u16)(val & 7) << 8);

      if (apu->triangle.enabled) {
        load_length_counter(&apu->triangle.length, val);
      }

      apu->triangle.reload_flag = true;
      break;

    case 0x0C:
      set_envelope(&apu->noise.envelope, val);
      apu->noise.length.new_halt = (val & 0x20) != 0;
      break;

    case 0x0E:
      apu->noise.mode         = (val & 0x80) != 0;
      apu->noise.timer_period = apu->timing.noise_periods[val & 0x0F];
      break;

    case 0x0F:
      if (apu->noise.enabled) {
        load_length_counter(&apu->noise.length, val);
      }

      apu->noise.envelope.start = true;
      break;

    case 0x10:
      apu->dmc.irq_enabled = (val & 0x80) != 0;
      apu->dmc.loop        = (val & 0x40) != 0;

      if (!apu->dmc.irq_enabled) {
        apu->dmc.irq_pending = false;
      }

      apu->dmc.rate_index   = val & 0x0F;
      apu->dmc.timer_period = apu->timing.dmc_periods[apu->dmc.rate_index] / 2;
      break;

    case 0x11:
      apu->dmc.output_level = val & 0x7F;
      break;

    case 0x12:
      apu->dmc.sample_address = (u16)(0xC000 | ((u16)val << 6));
      break;

    case 0x13:
      apu->dmc.sample_length = (u16)(((u16)val << 4) | 1);
      break;

    default:
      break;
  }
}

static void clock_frame_counter(NesAPU *apu) {
  private_NesAPU_FrameCounter *fc = &apu->frame_counter;

  if (fc->reset_pending) {
    if (fc->reset_delay > 0) {
      fc->reset_delay--;
    }

    if (fc->reset_delay == 0) {
      fc->reset_pending = false;
      fc->cycle         = 0;

      if (fc->mode == NES_APU_FRAME_5_STEP) {
        clock_quarter_frame(apu);
        clock_half_frame(apu);
      }

      return;
    }
  }

  fc->cycle++;

  const private_NesAPU_FrameEvent *events = fc->mode == NES_APU_FRAME_5_STEP
                                              ? apu->timing.frame_5_step
                                              : apu->timing.frame_4_step;

  u8 count = fc->mode == NES_APU_FRAME_5_STEP ? apu->timing.frame_5_step_count
                                              : apu->timing.frame_4_step_count;

  for (u8 i = 0; i < count; i++) {
    if (fc->cycle != events[i].cycle) {
      continue;
    }

    u8 flags = events[i].flags;

    if (flags & NES_APU_FRAME_QUARTER) {
      clock_quarter_frame(apu);
    }

    if (flags & NES_APU_FRAME_HALF) {
      clock_half_frame(apu);
    }

    if ((flags & NES_APU_FRAME_IRQ) && !fc->irq_inhibit) {
      fc->irq_pending = true;
    }

    if (i == count - 1 && (fc->mode == NES_APU_FRAME_4_STEP || flags == 0)) {
      fc->cycle = 0;
    }

    break;
  }

  if (fc->mode == NES_APU_FRAME_5_STEP && fc->cycle > events[count - 1].cycle) {
    fc->cycle = 0;
  }
}

static void clock_quarter_frame(NesAPU *apu) {
  clock_envelope(&apu->pulse1.envelope);
  clock_envelope(&apu->pulse2.envelope);
  clock_envelope(&apu->noise.envelope);
  clock_linear_counter(&apu->triangle);
}

static void clock_half_frame(NesAPU *apu) {
  clock_length_counter(&apu->pulse1.length);
  clock_length_counter(&apu->pulse2.length);
  clock_length_counter(&apu->triangle.length);
  clock_length_counter(&apu->noise.length);

  clock_sweep(&apu->pulse1, true);
  clock_sweep(&apu->pulse2, false);
}

static void clock_envelope(private_NesAPU_Envelope *envelope) {
  if (envelope->start) {
    envelope->start   = false;
    envelope->decay   = 15;
    envelope->divider = envelope->volume;
  } else if (envelope->divider > 0) {
    envelope->divider--;
  } else {
    envelope->divider = envelope->volume;

    if (envelope->decay > 0) {
      envelope->decay--;
    } else if (envelope->loop) {
      envelope->decay = 15;
    }
  }
}

static void clock_length_counter(private_NesAPU_LengthCounter *counter) {
  if (!counter->halt && counter->value > 0) {
    counter->value--;
  }
}

static void load_length_counter(private_NesAPU_LengthCounter *counter, u8 val) {
  counter->reload_value   = LENGTH_TABLE[val >> 3];
  counter->previous_value = counter->value;
  counter->reload_pending = true;
}

static void apply_length_counter_write(private_NesAPU_LengthCounter *counter) {
  if (counter->reload_pending) {
    if (counter->value == counter->previous_value) {
      counter->value = counter->reload_value;
    }

    counter->reload_pending = false;
  }

  counter->halt = counter->new_halt;
}

static void apply_length_counter_writes(NesAPU *apu) {
  apply_length_counter_write(&apu->pulse1.length);
  apply_length_counter_write(&apu->pulse2.length);
  apply_length_counter_write(&apu->triangle.length);
  apply_length_counter_write(&apu->noise.length);
}

static void clock_linear_counter(private_NesAPU_Triangle *triangle) {
  if (triangle->reload_flag) {
    triangle->linear_counter = triangle->linear_reload_value;
  } else if (triangle->linear_counter > 0) {
    triangle->linear_counter--;
  }

  if (!triangle->control) {
    triangle->reload_flag = false;
  }
}

static u16
pulse_target_period(const private_NesAPU_Pulse *pulse, bool channel1) {
  u32 change = pulse->timer_period >> pulse->sweep.shift;

  if (pulse->sweep.negate) {
    return (u16)(pulse->timer_period - change - (channel1 ? 1 : 0));
  }

  return clamp_u16((u32)pulse->timer_period + change);
}

static bool pulse_muted(const private_NesAPU_Pulse *pulse, bool channel1) {
  u32 change = pulse->timer_period >> pulse->sweep.shift;
  u32 target;

  if (pulse->sweep.negate) {
    u32 subtraction = change + (channel1 ? 1 : 0);

    if (pulse->timer_period < subtraction) {
      return true;
    }

    target = pulse->timer_period - subtraction;
  } else {
    target = pulse->timer_period + change;
  }

  return pulse->timer_period < 8 || target > 0x7FF;
}

static void clock_sweep(private_NesAPU_Pulse *pulse, bool channel1) {
  private_NesAPU_Sweep *sweep = &pulse->sweep;

  if (
    sweep->divider == 0 && sweep->enabled && sweep->shift != 0 &&
    !pulse_muted(pulse, channel1)
  ) {
    pulse->timer_period = pulse_target_period(pulse, channel1);
  }

  if (sweep->divider == 0 || sweep->reload) {
    sweep->divider = sweep->period;
    sweep->reload  = false;
  } else {
    sweep->divider--;
  }
}

static void clock_pulse_timer(private_NesAPU_Pulse *pulse) {
  if (pulse->timer_counter == 0) {
    pulse->timer_counter = pulse->timer_period;
    pulse->sequence      = (pulse->sequence + 1) & 7;
  } else {
    pulse->timer_counter--;
  }
}

static void clock_triangle_timer(NesAPU *apu) {
  private_NesAPU_Triangle *triangle = &apu->triangle;

  if (triangle->timer_counter == 0) {
    triangle->timer_counter = triangle->timer_period;

    if (
      triangle->enabled && triangle->length.value > 0 &&
      triangle->linear_counter > 0 && triangle->timer_period > 1
    ) {
      triangle->sequence = (triangle->sequence + 1) & 31;
    }
  } else {
    triangle->timer_counter--;
  }
}

static void clock_noise_timer(NesAPU *apu) {
  private_NesAPU_Noise *noise = &apu->noise;

  if (noise->timer_counter == 0) {
    noise->timer_counter = noise->timer_period - 1;

    u16 tap = noise->mode ? 6 : 1;
    u16 feedback =
      (noise->shift_register & 1) ^ ((noise->shift_register >> tap) & 1);

    noise->shift_register >>= 1;
    noise->shift_register |= feedback << 14;
  } else {
    noise->timer_counter--;
  }
}

static void request_dmc_dma(NesAPU *apu) {
  private_NesAPU_DMC *dmc = &apu->dmc;

  if (
    !dmc->enabled || !dmc->sample_buffer_empty || dmc->bytes_remaining == 0 ||
    dmc->dma_pending || dmc->dma_active || dmc->dma_delay > 0
  ) {
    return;
  }

  dmc->dma_addr    = dmc->current_address;
  dmc->dma_pending = true;
  dmc->dma_active  = true;
}

static void clock_dmc_reader(NesAPU *apu) {
  private_NesAPU_DMC *dmc = &apu->dmc;

  if (dmc->dma_delay > 0) {
    dmc->dma_delay--;
    if (dmc->dma_delay == 0) {
      request_dmc_dma(apu);
    }
  }

  if (dmc->dma_ready) {
    dmc->sample_buffer       = dmc->dma_val;
    dmc->sample_buffer_empty = false;

    dmc->dma_ready   = false;
    dmc->dma_pending = false;
    dmc->dma_active  = false;

    dmc->current_address++;

    if (dmc->current_address == 0) {
      dmc->current_address = 0x8000;
    }

    if (dmc->bytes_remaining > 0) {
      dmc->bytes_remaining--;
    }

    if (dmc->bytes_remaining == 0) {
      if (dmc->loop) {
        dmc->current_address = dmc->sample_address;
        dmc->bytes_remaining = dmc->sample_length;
      } else if (dmc->irq_enabled) {
        dmc->irq_pending = true;
      }
    }
  }

  request_dmc_dma(apu);
}

static void clock_dmc_output(NesAPU *apu) {
  private_NesAPU_DMC *dmc = &apu->dmc;

  if (!dmc->silence) {
    if (dmc->shift_register & 1) {
      if (dmc->output_level <= 125) {
        dmc->output_level += 2;
      }
    } else if (dmc->output_level >= 2) {
      dmc->output_level -= 2;
    }
  }

  dmc->shift_register >>= 1;

  if (dmc->bits_remaining > 0) {
    dmc->bits_remaining--;
  }

  if (dmc->bits_remaining == 0) {
    dmc->bits_remaining = 8;

    if (dmc->sample_buffer_empty) {
      dmc->silence = true;
    } else {
      dmc->silence             = false;
      dmc->shift_register      = dmc->sample_buffer;
      dmc->sample_buffer_empty = true;
      if (
        dmc->enabled && dmc->bytes_remaining > 0 && !dmc->dma_pending &&
        !dmc->dma_active && dmc->dma_delay == 0
      ) {
        dmc->dma_delay = 1;
      }
    }
  }
}

static void clock_dmc_timer(NesAPU *apu) {
  private_NesAPU_DMC *dmc = &apu->dmc;

  if (dmc->timer_counter == 0) {
    dmc->timer_counter = dmc->timer_period - 1;
    clock_dmc_output(apu);
  } else {
    dmc->timer_counter--;
  }
}

static u8 pulse_output(const private_NesAPU_Pulse *pulse, bool channel1) {
  if (
    !pulse->enabled || pulse->length.value == 0 ||
    pulse_muted(pulse, channel1) ||
    !DUTY_TABLE[pulse->duty & 3][pulse->sequence & 7]
  ) {
    return 0;
  }

  return pulse->envelope.constant_volume ? pulse->envelope.volume
                                         : pulse->envelope.decay;
}

static u8 triangle_output(const private_NesAPU_Triangle *triangle) {
  return TRIANGLE_TABLE[triangle->sequence & 31];
}

static u8 noise_output(const private_NesAPU_Noise *noise) {
  if (
    !noise->enabled || noise->length.value == 0 || (noise->shift_register & 1)
  ) {
    return 0;
  }

  return noise->envelope.constant_volume ? noise->envelope.volume
                                         : noise->envelope.decay;
}

static void update_mixer(NesAPU *apu) {
  apu->mixer.p1 = pulse_output(&apu->pulse1, true);
  apu->mixer.p2 = pulse_output(&apu->pulse2, false);
  apu->mixer.t  = triangle_output(&apu->triangle);
  apu->mixer.n  = noise_output(&apu->noise);
  apu->mixer.d  = apu->dmc.output_level;
}

static f64 mix_output(const private_NesAPU_Mixer *mixer) {
  u32 pulse_sum = mixer->p1 + mixer->p2;
  f64 pulse     = pulse_sum ? 95.88 / ((8128.0 / pulse_sum) + 100.0) : 0.0;

  f64 tnd_input =
    (mixer->t / 8227.0) + (mixer->n / 12241.0) + (mixer->d / 22638.0);
  f64 tnd = tnd_input ? 159.79 / ((1.0 / tnd_input) + 100.0) : 0.0;

  return pulse + tnd;
}

static void clock_output_filter(NesAPU *apu) {
  const f64 dt       = 1.0 / apu->timing.cpu_clock_hz;
  const f64 hp_rc    = 1.0 / (2.0 * 3.14159265358979323846 * 90.0);
  const f64 lp_rc    = 1.0 / (2.0 * 3.14159265358979323846 * 14000.0);
  const f64 input    = mix_output(&apu->mixer);
  const f64 hp_alpha = hp_rc / (hp_rc + dt);
  const f64 hp_output =
    hp_alpha * (apu->high_pass_output + input - apu->high_pass_input);
  const f64 lp_alpha = dt / (lp_rc + dt);

  apu->high_pass_input  = input;
  apu->high_pass_output = hp_output;
  apu->low_pass_output += lp_alpha * (hp_output - apu->low_pass_output);
  apu->audio_output = apu->low_pass_output;
}
