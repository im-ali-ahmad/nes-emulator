#include "cpu/cpu.h"

#include <stdbool.h>

typedef enum NesCPUFlag
{
	N = 0x80,
	V = 0x40,
	U = 0x20,
	B = 0x10,
	D = 0x08,
	I = 0x04,
	Z = 0x02,
	C = 0x01,
} Flag;

static inline void clock(NesCPU *c)
{
	c->steps++;
	c->clock(c->memory);
}

static inline void write(NesCPU *c, u16 addr, const u8 val)
{
	c->write(c->memory, addr, val);
	clock(c);
}

static inline u8 __read(NesCPU *c, u16 addr)
{
	c->read(c->memory, addr, &c->last_bus);
	clock(c);
	return c->last_bus;
}

static u8 read(NesCPU *c, u16 addr)
{
	if (c->dmcdma_pending)
	{
		c->dmcdma_pending = false;
		c->dmcdma_ready	  = false;

		bool was_halted = c->halted;

		if (!was_halted)
		{
			c->halted = true;
			clock(c);
		}

		__read(c, addr);

		if (c->steps & 1)
		{
			clock(c);
		}

		c->dmcdma_val	= __read(c, c->dmcdma_addr);
		c->dmcdma_ready = true;

		c->halted = was_halted;
		return __read(c, addr);
	}

	if (c->oamdma_pending)
	{
		c->oamdma_pending = false;
		c->oamdma_active  = true;

		c->halted = true;
		clock(c);

		if (c->steps & 1)
		{
			clock(c);
		}

		for (u16 _ = 0; _ < 256; _++)
		{
			u8 val = read(c, c->oamdma_addr++);
			write(c, 0x2004, val);
		}

		c->oamdma_active = false;
		c->halted		 = false;
		return read(c, addr);
	}

	return __read(c, addr);
}

static inline void push(NesCPU *c, const u8 val)
{
	write(c, 0x100 | c->sp--, val);
}

static inline void dummy_stack(NesCPU *c)
{
	read(c, 0x100 | c->sp);
}

static inline void dummy_push(NesCPU *c)
{
	dummy_stack(c);
	c->sp--;
}

static inline u8 pull(NesCPU *c)
{
	return read(c, ++c->sp | 0x100);
}

static inline void write16(NesCPU *c, u16 addr, const u16 val)
{
	write(c, addr, val >> 8);
	write(c, addr + 1, val & 8);
}

static inline u16 read16(NesCPU *c, u16 addr)
{
	u8 lo = read(c, addr);
	return lo | (read(c, addr + 1) << 8);
}

static inline void push16(NesCPU *c, const u16 val)
{
	push(c, val >> 8);
	push(c, val & 0xFF);
}

static inline u16 pull16(NesCPU *c)
{
	u8 lo = pull(c);
	return lo | (pull(c) << 8);
}

static inline bool get_flag(NesCPU *c, const Flag f)
{
	return c->p & f;
}

static void set_flag(NesCPU *c, const Flag f, const bool condition)
{
	u8 p = c->p;
	c->p = condition ? p | f : p & ~f;
}

static void reset(NesCPU *c)
{
	read16(c, c->pc);
	set_flag(c, U, true);
	set_flag(c, I, true);
	dummy_push(c);
	dummy_push(c);
	dummy_push(c);
	c->pc = read16(c, 0xFFFC);
}

static void interrupt(NesCPU *c)
{
	read16(c, c->pc);
	push16(c, c->pc);
	push(c, c->p | U & ~B);
	set_flag(c, I, true);

	u16 vector = 0xFFFE;
	if (c->nmi_pending)
	{
		c->nmi_pending = false;
		vector		   = 0xFFFA;
	}

	c->pc = read16(c, vector);
}

static void execute_opcode(NesCPU *cpu, const u8 byte);

void NesCPU_execute(NesCPU *c)
{
	if (c->jammed)
	{
		read(c, c->pc);
		return;
	}

	if (c->steps == 0)
	{
		reset(c);
		return;
	}

	bool irq_possible = !get_flag(c, I);

	u8 opcode = read(c, c->pc);
	execute_opcode(c, opcode);

	if (c->nmi_pending || (c->irq_line && irq_possible))
	{
		interrupt(c);
	}
}

typedef u16 (*Fetch)(NesCPU *c, bool force_dummy);
typedef void (*Execute)(NesCPU *c, u16 addr);

static u16 imm(NesCPU *c, bool *_)
{
	return c->pc++;
}

static u16 imp(NesCPU *c, bool *_)
{
	read(c, c->pc);
	return 0;
}

static u16 acc(NesCPU *c, bool *_)
{
	return imp(c, _);
}

static u16 rel(NesCPU *c, bool *_)
{
	return c->pc + (i8)read(c, c->pc++);
}

static u16 zp0(NesCPU *c, bool *_)
{
	return read(c, c->pc++);
}

static inline u16 __zp_index(NesCPU *c, u8 i)
{
	u8 zp = zp0(c, false);

	read(c, zp);

	return (u8)(zp + i);
}

static u16 zpx(NesCPU *c, bool *_)
{
	return __zp_index(c, c->x);
}

static u16 zpy(NesCPU *c, bool *_)
{
	return __zp_index(c, c->y);
}

static u16 ab(NesCPU *c, bool *_)
{
	u8 lo = read(c, c->pc++);
	u8 hi = read(c, c->pc++);

	return ((u16)hi << 8) | lo;
}

static inline u16 __ab_index(NesCPU *c, u8 i, bool *force_dummy)
{
	u16 base = ab(c, false);
	u16 addr = base + i;

	if ((force_dummy && *force_dummy) || (base & 0xFF00) != (addr & 0xFF00))
	{
		read(c, (base & 0xFF00) | (addr & 0x00FF));
	}

	return addr;
}

static u16 abx(NesCPU *c, bool *force_dummy)
{
	return __ab_index(c, c->x, force_dummy);
}

static u16 aby(NesCPU *c, bool *force_dummy)
{
	return __ab_index(c, c->y, force_dummy);
}

static u16 ind(NesCPU *c, bool *_)
{
	u16 ptr = ab(c, false);

	u8 lo = read(c, ptr);
	u8 hi = read(c, (ptr & 0xFF00) | ((ptr + 1) & 0x00FF));

	return ((u16)hi << 8) | lo;
}

static u16 idx(NesCPU *c, bool *_)
{
	u8 zp = zp0(c, false);
	read(c, zp);

	zp += c->x;

	u8 lo = read(c, zp);
	u8 hi = read(c, (u8)(zp + 1));

	return ((u16)hi << 8) | lo;
}

static u16 idy(NesCPU *c, bool *force_dummy)
{
	u8 zp = zp0(c, false);

	u8 lo = read(c, zp);
	u8 hi = read(c, (u8)(zp + 1));

	u16 base = ((u16)hi << 8) | lo;
	u16 addr = base + c->y;

	if ((force_dummy && *force_dummy) || (base & 0xFF00) != (addr & 0xFF00))
	{
		read(c, (base & 0xFF00) | (addr & 0x00FF));
	}

	return addr;
}

typedef struct NesCPUOPCode
{
	Fetch	fetch;
	Execute execute;
	bool	force_dummy;
} OPCode;

static const OPCode OPCODE_MAP[256] = {};

static void execute_opcode(NesCPU *cpu, const u8 byte)
{
	const OPCode OPCODE = OPCODE_MAP[byte];
	u16			 addr	= OPCODE.fetch(cpu, OPCODE.force_dummy);
	OPCODE.execute(cpu, addr);
}