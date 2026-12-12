#include "cpu.h"

#include "mmu.h"

#include <string.h>

NesCPU *NesCPU_new(
  GlobalMemory *memory, ReadMemory read, WriteMemory write, ClockMemory clock
) {
  NesCPU *cpu = (NesCPU *)calloc(1, sizeof(NesCPU));
  if (cpu) {
    cpu->memory = memory;
    cpu->read   = read;
    cpu->write  = write;
    cpu->clock  = clock;
    NesCPU_power_on(cpu);
  }

  return cpu;
}

void NesCPU_power_on(NesCPU *cpu) {
  if (!cpu) {
    return;
  }

  GlobalMemory *memory = cpu->memory;
  ReadMemory    read   = cpu->read;
  WriteMemory   write  = cpu->write;
  ClockMemory   clock  = cpu->clock;

  memset(cpu, 0, sizeof(NesCPU));
  cpu->memory = memory;
  cpu->read   = read;
  cpu->write  = write;
  cpu->clock  = clock;
  cpu->reset_pending = true;
}

void NesCPU_reset(NesCPU *cpu) {
  if (!cpu) {
    return;
  }

  cpu->reset_pending = true;
  cpu->jammed        = false;
  cpu->halted        = false;

  cpu->oamdma_pending = false;
  cpu->oamdma_active  = false;
  cpu->oamdma_phase   = NES_CPU_OAM_DMA_IDLE;

  cpu->dmcdma_pending = false;
  cpu->dmcdma_active  = false;
  cpu->dmcdma_ready   = false;
  cpu->dmcdma_phase   = NES_CPU_DMC_DMA_IDLE;

  cpu->nmi_previous      = cpu->nmi_line;
  cpu->nmi_edge_detected = false;
  cpu->nmi_edge_deferred = false;
  cpu->nmi_pending       = false;

  cpu->irq_line_sampled     = false;
  cpu->irq_detector_pending = false;
  cpu->irq_sampled          = false;
  cpu->interrupt_pending    = false;
}

typedef enum NesCPUFlag {
  N = 0x80,
  V = 0x40,
  U = 0x20,
  B = 0x10,
  D = 0x08,
  I = 0x04,
  Z = 0x02,
  C = 0x01,
} Flag;

static inline void clock(NesCPU *c) {
  c->steps++;
  c->bus_cycles++;
  c->clock(c->memory);

  if (c->nmi_edge_detected)
    c->nmi_pending = true;
  c->nmi_edge_detected =
    (c->nmi_line && !c->nmi_previous) || c->nmi_edge_deferred;
  c->nmi_edge_deferred = false;
  c->nmi_previous      = c->nmi_line;

  c->irq_sampled          = c->irq_detector_pending;
  c->irq_detector_pending = c->irq_line_sampled;
  c->irq_line_sampled     = c->irq_line;
}

static inline void raw_write(NesCPU *c, u16 addr, const u8 val) {
  c->write(c->memory, addr, val);
  clock(c);
}

static inline u8 raw_read(NesCPU *c, u16 addr) {
  c->read(c->memory, addr, &c->last_bus);
  clock(c);
  return c->last_bus;
}

static inline void update_halted(NesCPU *c) {
  c->halted = c->oamdma_active || c->dmcdma_active;
}

static inline void begin_dmc_dma(NesCPU *c, bool halt_already_done) {
  c->dmcdma_pending = false;
  c->dmcdma_ready   = false;
  c->dmcdma_active  = true;
  c->dmcdma_phase =
    halt_already_done ? NES_CPU_DMC_DMA_DUMMY : NES_CPU_DMC_DMA_HALT;

  if (c->memory && c->memory->apu) {
    c->memory->apu->dmc.dma_pending = false;
  }

  update_halted(c);
}

static inline void dmc_dma_get(NesCPU *c) {
  c->read(c->memory, c->dmcdma_addr, &c->last_bus);
  c->dmcdma_val   = c->last_bus;
  c->dmcdma_ready = true;
  clock(c);
}

static void finish_dmc_dma(NesCPU *c, u16 halt_addr, bool halt_already_done) {
  begin_dmc_dma(c, halt_already_done);

  while (c->dmcdma_phase != NES_CPU_DMC_DMA_IDLE) {
    switch (c->dmcdma_phase) {
      case NES_CPU_DMC_DMA_HALT:
        raw_read(c, halt_addr);
        c->dmcdma_phase = NES_CPU_DMC_DMA_DUMMY;
        break;

      case NES_CPU_DMC_DMA_DUMMY:
        raw_read(c, halt_addr);
        c->dmcdma_phase =
          (c->bus_cycles & 1) ? NES_CPU_DMC_DMA_GET : NES_CPU_DMC_DMA_ALIGN;
        break;

      case NES_CPU_DMC_DMA_ALIGN:
        raw_read(c, halt_addr);
        c->dmcdma_phase = NES_CPU_DMC_DMA_GET;
        break;

      case NES_CPU_DMC_DMA_GET:
        dmc_dma_get(c);
        c->dmcdma_phase  = NES_CPU_DMC_DMA_IDLE;
        c->dmcdma_active = false;
        update_halted(c);
        break;

      case NES_CPU_DMC_DMA_IDLE:
        break;
    }
  }
}

static void finish_oam_dma(NesCPU *c, u16 halt_addr) {
  c->oamdma_pending = false;
  c->oamdma_active  = true;
  c->oamdma_index   = 0;
  c->oamdma_phase   = NES_CPU_OAM_DMA_HALT;
  update_halted(c);

  raw_read(c, halt_addr);
  if (c->dmcdma_pending) {
    finish_dmc_dma(c, halt_addr, true);
  }

  c->oamdma_phase =
    (c->bus_cycles & 1) ? NES_CPU_OAM_DMA_GET : NES_CPU_OAM_DMA_ALIGN;

  while (c->oamdma_phase != NES_CPU_OAM_DMA_IDLE) {
    switch (c->oamdma_phase) {
      case NES_CPU_OAM_DMA_ALIGN:
        if (c->dmcdma_pending) {
          finish_dmc_dma(c, halt_addr, true);
          c->oamdma_phase =
            (c->bus_cycles & 1) ? NES_CPU_OAM_DMA_GET : NES_CPU_OAM_DMA_ALIGN;
        } else {
          raw_read(c, halt_addr);
          c->oamdma_phase = NES_CPU_OAM_DMA_GET;
        }
        break;

      case NES_CPU_OAM_DMA_GET:
        if (c->dmcdma_pending) {
          raw_read(c, c->oamdma_addr);
          finish_dmc_dma(c, c->oamdma_addr, true);
          c->oamdma_phase =
            (c->bus_cycles & 1) ? NES_CPU_OAM_DMA_GET : NES_CPU_OAM_DMA_ALIGN;
          break;
        }

        c->oamdma_latch = raw_read(c, c->oamdma_addr);
        c->oamdma_phase = NES_CPU_OAM_DMA_PUT;
        break;

      case NES_CPU_OAM_DMA_PUT:
        raw_write(c, 0x2004, c->oamdma_latch);
        c->oamdma_addr++;
        c->oamdma_index++;
        c->oamdma_phase =
          c->oamdma_index == 256 ? NES_CPU_OAM_DMA_IDLE : NES_CPU_OAM_DMA_GET;
        break;

      case NES_CPU_OAM_DMA_HALT:
      case NES_CPU_OAM_DMA_IDLE:
        break;
    }
  }

  c->oamdma_active = false;
  update_halted(c);
}

static u8 read(NesCPU *c, u16 addr) {
  if (c->oamdma_pending) {
    finish_oam_dma(c, addr);
  }

  while (c->dmcdma_pending) {
    finish_dmc_dma(c, addr, false);
  }

  return raw_read(c, addr);
}

static inline void write(NesCPU *c, u16 addr, const u8 val) {
  raw_write(c, addr, val);
}

static inline void push(NesCPU *c, const u8 val) {
  write(c, 0x100 | c->sp--, val);
}

static inline void dummy_stack(NesCPU *c) {
  read(c, 0x100 | c->sp);
}

static inline void dummy_push(NesCPU *c) {
  dummy_stack(c);
  c->sp--;
}

static inline u8 pull(NesCPU *c) {
  return read(c, ++c->sp | 0x100);
}

static inline bool get_flag(NesCPU *c, const Flag f) {
  return c->p & f;
}

static void set_flag(NesCPU *c, const Flag f, const bool condition) {
  u8 p = c->p;
  c->p = condition ? p | f : p & ~f;
}

static void reset(NesCPU *c) {
  read(c, c->pc);
  read(c, c->pc);
  set_flag(c, B, false);
  set_flag(c, U, true);
  set_flag(c, I, true);
  dummy_push(c);
  dummy_push(c);
  dummy_push(c);
  c->pc = read(c, 0xFFFC);
  c->pc |= read(c, 0xFFFD) << 8;
}

static inline bool select_interrupt_vector(NesCPU *c) {
  bool nmi             = c->nmi_pending || c->nmi_edge_detected;
  c->nmi_pending       = false;
  c->nmi_edge_detected = false;
  return nmi;
}

static inline void
poll_interrupts(NesCPU *c, bool irq_disabled, bool irq_sampled) {
  if (c->interrupt_pending)
    return;

  if (c->nmi_pending) {
    c->interrupt_pending = true;
  } else if (irq_sampled && !irq_disabled) {
    c->interrupt_pending = true;
  }
}

static void fetch_interrupt_vector(NesCPU *c, bool nmi) {
  u16 vector = nmi ? 0xFFFA : 0xFFFE;
  u8  lo     = read(c, vector);
  set_flag(c, I, true);
  u8 hi = read(c, vector + 1);
  c->pc = ((u16)hi << 8) | lo;
}

static void interrupt(NesCPU *c) {
  read(c, c->pc);
  read(c, c->pc);
  push(c, c->pc >> 8);
  push(c, c->pc & 0xFF);
  bool nmi = select_interrupt_vector(c);
  push(c, (c->p | U) & ~B);
  fetch_interrupt_vector(c, nmi);
}

static void execute_opcode(NesCPU *cpu, const u8 byte, bool irq_disabled);

void NesCPU_execute(NesCPU *c) {
  if (c->reset_pending) {
    c->reset_pending = false;
    reset(c);
    return;
  }

  if (c->jammed) {
    read(c, c->pc);
    return;
  }

  if (c->interrupt_pending) {
    c->interrupt_pending = false;
    interrupt(c);
    return;
  }

  u8 opcode = read(c, c->pc++);
  execute_opcode(c, opcode, get_flag(c, I));
}

typedef u16 (*Fetch)(NesCPU *c, bool force_dummy);
typedef void (*Execute)(NesCPU *c, u16 addr);

static u16 imm(NesCPU *c, bool _) {
  return c->pc++;
}

static u16 imp(NesCPU *c, bool _) {
  read(c, c->pc);
  return 0;
}

static u16 ipn(NesCPU *c, bool _) {
  return c->pc;
}

static u16 acc(NesCPU *c, bool _) {
  return imp(c, _);
}

static u16 rel(NesCPU *c, bool _) {
  return read(c, c->pc++);
}

static u16 zp0(NesCPU *c, bool _) {
  return read(c, c->pc++);
}

static inline u16 __zp_index(NesCPU *c, u8 i) {
  u8 zp = zp0(c, false);

  read(c, zp);

  return (u8)(zp + i);
}

static u16 zpx(NesCPU *c, bool _) {
  return __zp_index(c, c->x);
}

static u16 zpy(NesCPU *c, bool _) {
  return __zp_index(c, c->y);
}

static u16 ab0(NesCPU *c, bool _) {
  u8 lo = read(c, c->pc++);
  u8 hi = read(c, c->pc++);

  return ((u16)hi << 8) | lo;
}

static inline u16 __ab_index(NesCPU *c, u8 i, bool force_dummy) {
  u16 base = ab0(c, false);
  u16 addr = base + i;

  if (force_dummy || (base & 0xFF00) != (addr & 0xFF00)) {
    read(c, (base & 0xFF00) | (addr & 0x00FF));
  }

  return addr;
}

static u16 abx(NesCPU *c, bool force_dummy) {
  return __ab_index(c, c->x, force_dummy);
}

static u16 aby(NesCPU *c, bool force_dummy) {
  return __ab_index(c, c->y, force_dummy);
}

static u16 ind(NesCPU *c, bool _) {
  u16 ptr = ab0(c, false);

  u8 lo = read(c, ptr);
  u8 hi = read(c, (ptr & 0xFF00) | ((ptr + 1) & 0x00FF));

  return ((u16)hi << 8) | lo;
}

static u16 idx(NesCPU *c, bool _) {
  u8 zp = zp0(c, false);
  read(c, zp);

  zp += c->x;

  u8 lo = read(c, zp);
  u8 hi = read(c, (u8)(zp + 1));

  return ((u16)hi << 8) | lo;
}

static u16 idy(NesCPU *c, bool force_dummy) {
  u8 zp = zp0(c, false);

  u8 lo = read(c, zp);
  u8 hi = read(c, (u8)(zp + 1));

  u16 base = ((u16)hi << 8) | lo;
  u16 addr = base + c->y;

  if (force_dummy || (base & 0xFF00) != (addr & 0xFF00)) {
    read(c, (base & 0xFF00) | (addr & 0x00FF));
  }

  return addr;
}

static inline void set_zn(NesCPU *c, u8 val) {
  set_flag(c, Z, val == 0);
  set_flag(c, N, val & 0x80);
}

static void execute_branch(NesCPU *c, i8 offset) {
  u16 old = c->pc;
  read(c, old);
  c->pc += offset;

  if ((c->pc & 0xFF00) != (old & 0xFF00)) {
    poll_interrupts(c, get_flag(c, I), c->irq_detector_pending);
    read(c, (old & 0xFF00) | (c->pc & 0xFF));
  }
}

static void adc(NesCPU *c, u16 addr) {
  u8  value  = read(c, addr);
  u8  a      = c->a;
  u16 result = (u16)a + value + get_flag(c, C);

  u8 result8 = (u8)result;

  set_flag(c, C, result > 0xFF);
  set_flag(c, V, (~(a ^ value) & (a ^ result8) & 0x80) != 0);

  c->a = result8;
  set_zn(c, result8);
}

static void sbc(NesCPU *c, u16 addr) {
  u8  value  = read(c, addr);
  u8  a      = c->a;
  u16 result = (u16)a - value - !get_flag(c, C);

  u8 result8 = (u8)result;

  set_flag(c, C, result < 0x100);
  set_flag(c, V, ((a ^ result8) & (a ^ value) & 0x80) != 0);

  c->a = result8;
  set_zn(c, result8);
}

static void ana(NesCPU *c, u16 addr) {
  c->a &= read(c, addr);
  set_zn(c, c->a);
}

static void eor(NesCPU *c, u16 addr) {
  c->a ^= read(c, addr);
  set_zn(c, c->a);
}

static void ora(NesCPU *c, u16 addr) {
  c->a |= read(c, addr);
  set_zn(c, c->a);
}

static void asl(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);

  write(c, addr, value);

  set_flag(c, C, value & 0x80);
  value <<= 1;

  write(c, addr, value);
  set_zn(c, value);
}

static void lsr(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);

  write(c, addr, value);

  set_flag(c, C, value & 0x01);
  value >>= 1;

  write(c, addr, value);
  set_zn(c, value);
}

static void rol(NesCPU *c, u16 addr) {
  u8   value = read(c, addr);
  bool carry = get_flag(c, C);

  write(c, addr, value);

  set_flag(c, C, value & 0x80);
  value = (value << 1) | carry;

  write(c, addr, value);
  set_zn(c, value);
}

static void ror(NesCPU *c, u16 addr) {
  u8   value = read(c, addr);
  bool carry = get_flag(c, C);

  write(c, addr, value);

  set_flag(c, C, value & 0x01);
  value = (value >> 1) | (carry << 7);

  write(c, addr, value);
  set_zn(c, value);
}

static void sla(NesCPU *c, u16 addr) {
  u8 value = c->a;
  set_flag(c, C, value & 0x80);

  value <<= 1;
  c->a = value;

  set_zn(c, value);
}

static void lra(NesCPU *c, u16 addr) {
  u8 value = c->a;
  set_flag(c, C, value & 0x01);

  value >>= 1;
  c->a = value;

  set_zn(c, value);
}

static void arl(NesCPU *c, u16 addr) {
  u8   value = c->a;
  bool carry = get_flag(c, C);

  set_flag(c, C, value & 0x80);
  value = (value << 1) | carry;

  c->a = value;
  set_zn(c, value);
}

static void rar(NesCPU *c, u16 addr) {
  u8   value = c->a;
  bool carry = get_flag(c, C);

  set_flag(c, C, value & 0x01);
  value = (value >> 1) | (carry << 7);

  c->a = value;
  set_zn(c, value);
}

static void bcc(NesCPU *c, u16 addr) {
  if (!get_flag(c, C))
    execute_branch(c, (i8)addr);
}

static void bcs(NesCPU *c, u16 addr) {
  if (get_flag(c, C))
    execute_branch(c, (i8)addr);
}

static void beq(NesCPU *c, u16 addr) {
  if (get_flag(c, Z))
    execute_branch(c, (i8)addr);
}

static void bmi(NesCPU *c, u16 addr) {
  if (get_flag(c, N))
    execute_branch(c, (i8)addr);
}

static void bne(NesCPU *c, u16 addr) {
  if (!get_flag(c, Z))
    execute_branch(c, (i8)addr);
}

static void bpl(NesCPU *c, u16 addr) {
  if (!get_flag(c, N))
    execute_branch(c, (i8)addr);
}

static void bvc(NesCPU *c, u16 addr) {
  if (!get_flag(c, V))
    execute_branch(c, (i8)addr);
}

static void bvs(NesCPU *c, u16 addr) {
  if (get_flag(c, V))
    execute_branch(c, (i8)addr);
}

static void cmp(NesCPU *c, u16 addr) {
  u8 value  = read(c, addr);
  u8 result = c->a - value;

  set_flag(c, C, c->a >= value);
  set_zn(c, result);
}

static void cpx(NesCPU *c, u16 addr) {
  u8 value  = read(c, addr);
  u8 result = c->x - value;

  set_flag(c, C, c->x >= value);
  set_zn(c, result);
}

static void cpy(NesCPU *c, u16 addr) {
  u8 value  = read(c, addr);
  u8 result = c->y - value;

  set_flag(c, C, c->y >= value);
  set_zn(c, result);
}

static void lda(NesCPU *c, u16 addr) {
  c->a = read(c, addr);
  set_zn(c, c->a);
}

static void ldx(NesCPU *c, u16 addr) {
  c->x = read(c, addr);
  set_zn(c, c->x);
}

static void ldy(NesCPU *c, u16 addr) {
  c->y = read(c, addr);
  set_zn(c, c->y);
}

static void lax(NesCPU *c, u16 addr) {
  c->a = c->x = read(c, addr);
  set_zn(c, c->a);
}

static void las(NesCPU *c, u16 addr) {
  u8 value = read(c, addr) & c->sp;
  c->a = c->x = c->sp = value;
  set_zn(c, value);
}

static void lxa(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  c->a = c->x = value;
  set_zn(c, c->a);
}

static void sta(NesCPU *c, u16 addr) {
  write(c, addr, c->a);
}

static void stx(NesCPU *c, u16 addr) {
  write(c, addr, c->x);
}

static void sty(NesCPU *c, u16 addr) {
  write(c, addr, c->y);
}

static void sax(NesCPU *c, u16 addr) {
  write(c, addr, c->a & c->x);
}

static void ahx(NesCPU *c, u16 addr) {
  write(c, addr, c->a & c->x & ((addr >> 8) + 1));
}

static void shx(NesCPU *c, u16 addr) {
  u8 value = c->x & ((addr >> 8) + 1);

  if ((addr & 0xFF) < (c->y & 0xFF))
    addr = (value << 8) | (addr & 0xFF);

  write(c, addr, value);
}

static void shy(NesCPU *c, u16 addr) {
  u8 value = c->y & ((addr >> 8) + 1);

  if ((addr & 0xFF) < (c->x & 0xFF))
    addr = (value << 8) | (addr & 0xFF);

  write(c, addr, value);
}

static void tas(NesCPU *c, u16 addr) {
  c->sp = c->a & c->x;
  write(c, addr, c->sp & ((addr >> 8) + 1));
}

static void inc(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);
  value++;
  write(c, addr, value);
  set_zn(c, value);
}

static void dec(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);
  value--;
  write(c, addr, value);
  set_zn(c, value);
}

static void inx(NesCPU *c, u16 addr) {
  c->x++;
  set_zn(c, c->x);
}

static void iny(NesCPU *c, u16 addr) {
  c->y++;
  set_zn(c, c->y);
}

static void dex(NesCPU *c, u16 addr) {
  c->x--;
  set_zn(c, c->x);
}

static void dey(NesCPU *c, u16 addr) {
  c->y--;
  set_zn(c, c->y);
}

static void bit(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);

  set_flag(c, Z, (c->a & value) == 0);
  set_flag(c, V, value & 0x40);
  set_flag(c, N, value & 0x80);
}

static void tax(NesCPU *c, u16 addr) {
  c->x = c->a;
  set_zn(c, c->x);
}

static void tay(NesCPU *c, u16 addr) {
  c->y = c->a;
  set_zn(c, c->y);
}

static void tsx(NesCPU *c, u16 addr) {
  c->x = c->sp;
  set_zn(c, c->x);
}

static void txa(NesCPU *c, u16 addr) {
  c->a = c->x;
  set_zn(c, c->a);
}

static void txs(NesCPU *c, u16 addr) {
  c->sp = c->x;
}

static void tya(NesCPU *c, u16 addr) {
  c->a = c->y;
  set_zn(c, c->a);
}

static void pha(NesCPU *c, u16 addr) {
  push(c, c->a);
}

static void php(NesCPU *c, u16 addr) {
  push(c, c->p | B | U);
}

static void pla(NesCPU *c, u16 addr) {
  dummy_stack(c);
  c->a = pull(c);
  set_zn(c, c->a);
}

static void plp(NesCPU *c, u16 addr) {
  dummy_stack(c);
  c->p = (pull(c) & ~B) | U;
}

static void clc(NesCPU *c, u16 addr) {
  set_flag(c, C, false);
}

static void cld(NesCPU *c, u16 addr) {
  set_flag(c, D, false);
}

static void cli(NesCPU *c, u16 addr) {
  set_flag(c, I, false);
}

static void clv(NesCPU *c, u16 addr) {
  set_flag(c, V, false);
}

static void sec(NesCPU *c, u16 addr) {
  set_flag(c, C, true);
}

static void sed(NesCPU *c, u16 addr) {
  set_flag(c, D, true);
}

static void sei(NesCPU *c, u16 addr) {
  set_flag(c, I, true);
}

static void brk(NesCPU *c, u16 addr) {
  c->pc++;
  push(c, c->pc >> 8);
  push(c, c->pc & 0xFF);
  bool nmi = select_interrupt_vector(c);
  push(c, c->p | B | U);
  fetch_interrupt_vector(c, nmi);
}

static void jmp(NesCPU *c, u16 addr) {
  c->pc = addr;
}

static void jsr(NesCPU *c, u16 addr) {
  u8  lo  = read(c, addr);
  u16 ret = c->pc;

  dummy_stack(c);
  push(c, ret >> 8);
  push(c, ret & 0xFF);

  u8 hi = read(c, c->pc++);
  c->pc = ((u16)hi << 8) | lo;
}

static void rti(NesCPU *c, u16 addr) {
  dummy_stack(c);

  c->p  = (pull(c) & ~B) | U;
  u8 lo = pull(c);
  u8 hi = pull(c);

  c->pc = ((u16)hi << 8) | lo;
}

static void rts(NesCPU *c, u16 addr) {
  dummy_stack(c);

  u8 lo = pull(c);
  u8 hi = pull(c);

  c->pc = (((u16)hi << 8) | lo) + 1;
  read(c, c->pc);
}

static void nop(NesCPU *c, u16 addr) {
  read(c, addr);
}

static void dcp(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);
  value--;
  write(c, addr, value);

  u8 result = c->a - value;
  set_flag(c, C, c->a >= value);
  set_zn(c, result);
}

static void isc(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);
  value++;
  write(c, addr, value);

  u16 result  = (u16)c->a - value - !get_flag(c, C);
  u8  result8 = (u8)result;

  set_flag(c, C, result < 0x100);
  set_flag(c, V, ((c->a ^ result8) & (c->a ^ value) & 0x80) != 0);

  c->a = result8;
  set_zn(c, result8);
}

static void slo(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);

  set_flag(c, C, value & 0x80);
  value <<= 1;
  write(c, addr, value);

  c->a |= value;
  set_zn(c, c->a);
}

static void rla(NesCPU *c, u16 addr) {
  u8   value = read(c, addr);
  bool carry = get_flag(c, C);
  write(c, addr, value);

  set_flag(c, C, value & 0x80);
  value = (value << 1) | carry;
  write(c, addr, value);

  c->a &= value;
  set_zn(c, c->a);
}

static void sre(NesCPU *c, u16 addr) {
  u8 value = read(c, addr);
  write(c, addr, value);

  set_flag(c, C, value & 0x01);
  value >>= 1;
  write(c, addr, value);

  c->a ^= value;
  set_zn(c, c->a);
}

static void rra(NesCPU *c, u16 addr) {
  u8   value = read(c, addr);
  bool carry = get_flag(c, C);
  write(c, addr, value);

  set_flag(c, C, value & 0x01);
  value = (value >> 1) | (carry << 7);
  write(c, addr, value);

  u16 result  = (u16)c->a + value + get_flag(c, C);
  u8  result8 = (u8)result;

  set_flag(c, C, result > 0xFF);
  set_flag(c, V, (~(c->a ^ value) & (c->a ^ result8) & 0x80) != 0);

  c->a = result8;
  set_zn(c, result8);
}

static void anc(NesCPU *c, u16 addr) {
  c->a &= read(c, addr);
  set_zn(c, c->a);
  set_flag(c, C, c->a & 0x80);
}

static void alr(NesCPU *c, u16 addr) {
  c->a &= read(c, addr);
  set_flag(c, C, c->a & 0x01);
  c->a >>= 1;
  set_zn(c, c->a);
}

static void arr(NesCPU *c, u16 addr) {
  u8   value = c->a & read(c, addr);
  bool carry = get_flag(c, C);

  c->a = (value >> 1) | (carry << 7);
  set_zn(c, c->a);
  set_flag(c, C, c->a & 0x40);
  set_flag(c, V, ((c->a >> 6) ^ (c->a >> 5)) & 1);
}

static void axs(NesCPU *c, u16 addr) {
  u8 value  = read(c, addr);
  u8 result = (c->a & c->x) - value;

  set_flag(c, C, (c->a & c->x) >= value);
  c->x = result;
  set_zn(c, c->x);
}

static void xaa(NesCPU *c, u16 addr) {
  c->a = (c->a | 0xEE) & c->x & read(c, addr);
  set_zn(c, c->a);
}

static void kil(NesCPU *c, u16 addr) {
  c->jammed = true;
}

typedef struct NesCPUOPCode {
  Fetch   fetch;
  Execute execute;
  bool    force_dummy;
} OPCode;

static const OPCode OPCODE_MAP[256] = {
  {imp, brk, false},
  {idx, ora, false},
  {imp, kil, false},
  {idx, slo, false},
  {zp0, nop, false},
  {zp0, ora, false},
  {zp0, asl, false},
  {zp0, slo, false},
  {imp, php, false},
  {imm, ora, false},
  {acc, sla, false},
  {imm, anc, false},
  {ab0, nop, false},
  {ab0, ora, false},
  {ab0, asl, false},
  {ab0, slo, false},
  {rel, bpl, false},
  {idy, ora, false},
  {imp, kil, false},
  {idy, slo, true },
  {zpx, nop, false},
  {zpx, ora, false},
  {zpx, asl, false},
  {zpx, slo, false},
  {imp, clc, false},
  {aby, ora, false},
  {ipn, nop, false},
  {aby, slo, true },
  {abx, nop, false},
  {abx, ora, false},
  {abx, asl, true },
  {abx, slo, true },
  {imm, jsr, false},
  {idx, ana, false},
  {imp, kil, false},
  {idx, rla, false},
  {zp0, bit, false},
  {zp0, ana, false},
  {zp0, rol, false},
  {zp0, rla, false},
  {imp, plp, false},
  {imm, ana, false},
  {acc, arl, false},
  {imm, anc, false},
  {ab0, bit, false},
  {ab0, ana, false},
  {ab0, rol, false},
  {ab0, rla, false},
  {rel, bmi, false},
  {idy, ana, false},
  {imp, kil, false},
  {idy, rla, true },
  {zpx, nop, false},
  {zpx, ana, false},
  {zpx, rol, false},
  {zpx, rla, false},
  {imp, sec, false},
  {aby, ana, false},
  {ipn, nop, false},
  {aby, rla, true },
  {abx, nop, false},
  {abx, ana, false},
  {abx, rol, true },
  {abx, rla, true },
  {imp, rti, false},
  {idx, eor, false},
  {imp, kil, false},
  {idx, sre, false},
  {zp0, nop, false},
  {zp0, eor, false},
  {zp0, lsr, false},
  {zp0, sre, false},
  {imp, pha, false},
  {imm, eor, false},
  {acc, lra, false},
  {imm, alr, false},
  {ab0, jmp, false},
  {ab0, eor, false},
  {ab0, lsr, false},
  {ab0, sre, false},
  {rel, bvc, false},
  {idy, eor, false},
  {imp, kil, false},
  {idy, sre, true },
  {zpx, nop, false},
  {zpx, eor, false},
  {zpx, lsr, false},
  {zpx, sre, false},
  {imp, cli, false},
  {aby, eor, false},
  {ipn, nop, false},
  {aby, sre, true },
  {abx, nop, false},
  {abx, eor, false},
  {abx, lsr, true },
  {abx, sre, true },
  {imp, rts, false},
  {idx, adc, false},
  {imp, kil, false},
  {idx, rra, false},
  {zp0, nop, false},
  {zp0, adc, false},
  {zp0, ror, false},
  {zp0, rra, false},
  {imp, pla, false},
  {imm, adc, false},
  {acc, rar, false},
  {imm, arr, false},
  {ind, jmp, false},
  {ab0, adc, false},
  {ab0, ror, false},
  {ab0, rra, false},
  {rel, bvs, false},
  {idy, adc, false},
  {imp, kil, false},
  {idy, rra, true },
  {zpx, nop, false},
  {zpx, adc, false},
  {zpx, ror, false},
  {zpx, rra, false},
  {imp, sei, false},
  {aby, adc, false},
  {ipn, nop, false},
  {aby, rra, true },
  {abx, nop, false},
  {abx, adc, false},
  {abx, ror, true },
  {abx, rra, true },
  {imm, nop, false},
  {idx, sta, false},
  {imm, nop, false},
  {idx, sax, false},
  {zp0, sty, false},
  {zp0, sta, false},
  {zp0, stx, false},
  {zp0, sax, false},
  {imp, dey, false},
  {imm, nop, false},
  {imp, txa, false},
  {imm, xaa, false},
  {ab0, sty, false},
  {ab0, sta, false},
  {ab0, stx, false},
  {ab0, sax, false},
  {rel, bcc, false},
  {idy, sta, true },
  {imp, kil, false},
  {idy, ahx, true },
  {zpx, sty, false},
  {zpx, sta, false},
  {zpy, stx, false},
  {zpy, sax, false},
  {imp, tya, false},
  {aby, sta, true },
  {imp, txs, false},
  {aby, tas, true },
  {abx, shy, true },
  {abx, sta, true },
  {aby, shx, true },
  {aby, ahx, true },
  {imm, ldy, false},
  {idx, lda, false},
  {imm, ldx, false},
  {idx, lax, false},
  {zp0, ldy, false},
  {zp0, lda, false},
  {zp0, ldx, false},
  {zp0, lax, false},
  {imp, tay, false},
  {imm, lda, false},
  {imp, tax, false},
  {imm, lxa, false},
  {ab0, ldy, false},
  {ab0, lda, false},
  {ab0, ldx, false},
  {ab0, lax, false},
  {rel, bcs, false},
  {idy, lda, false},
  {imp, kil, false},
  {idy, lax, false},
  {zpx, ldy, false},
  {zpx, lda, false},
  {zpy, ldx, false},
  {zpy, lax, false},
  {imp, clv, false},
  {aby, lda, false},
  {imp, tsx, false},
  {aby, las, false},
  {abx, ldy, false},
  {abx, lda, false},
  {aby, ldx, false},
  {aby, lax, false},
  {imm, cpy, false},
  {idx, cmp, false},
  {imm, nop, false},
  {idx, dcp, false},
  {zp0, cpy, false},
  {zp0, cmp, false},
  {zp0, dec, false},
  {zp0, dcp, false},
  {imp, iny, false},
  {imm, cmp, false},
  {imp, dex, false},
  {imm, axs, false},
  {ab0, cpy, false},
  {ab0, cmp, false},
  {ab0, dec, false},
  {ab0, dcp, false},
  {rel, bne, false},
  {idy, cmp, false},
  {imp, kil, false},
  {idy, dcp, true },
  {zpx, nop, false},
  {zpx, cmp, false},
  {zpx, dec, false},
  {zpx, dcp, false},
  {imp, cld, false},
  {aby, cmp, false},
  {ipn, nop, false},
  {aby, dcp, true },
  {abx, nop, false},
  {abx, cmp, false},
  {abx, dec, true },
  {abx, dcp, true },
  {imm, cpx, false},
  {idx, sbc, false},
  {imm, nop, false},
  {idx, isc, false},
  {zp0, cpx, false},
  {zp0, sbc, false},
  {zp0, inc, false},
  {zp0, isc, false},
  {imp, inx, false},
  {imm, sbc, false},
  {ipn, nop, false},
  {imm, sbc, false},
  {ab0, cpx, false},
  {ab0, sbc, false},
  {ab0, inc, false},
  {ab0, isc, false},
  {rel, beq, false},
  {idy, sbc, false},
  {imp, kil, false},
  {idy, isc, true },
  {zpx, nop, false},
  {zpx, sbc, false},
  {zpx, inc, false},
  {zpx, isc, false},
  {imp, sed, false},
  {aby, sbc, false},
  {ipn, nop, false},
  {aby, isc, true },
  {abx, nop, false},
  {abx, sbc, false},
  {abx, inc, true },
  {abx, isc, true },
};

static void execute_opcode(NesCPU *cpu, const u8 byte, bool irq_disabled) {
  const OPCode OPCODE = OPCODE_MAP[byte];
  bool         branch = (byte & 0x1F) == 0x10;
  if (branch) {
    poll_interrupts(cpu, irq_disabled, cpu->irq_detector_pending);
  }

  u16 addr = OPCODE.fetch(cpu, OPCODE.force_dummy);
  OPCODE.execute(cpu, addr);

  if (!branch && byte != 0x00) {
    bool poll_irq_disabled = byte == 0x40 ? get_flag(cpu, I) : irq_disabled;
    poll_interrupts(cpu, poll_irq_disabled, cpu->irq_sampled);
  }
}
