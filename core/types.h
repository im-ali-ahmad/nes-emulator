#ifndef TYPES_H
#define TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef int8_t  i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

typedef float  f32;
typedef double f64;

typedef size_t size;

typedef struct GlobalMemory GlobalMemory;
typedef void (*ReadMemory)(GlobalMemory *memory, u16 addr, u8 *val);
typedef void (*WriteMemory)(GlobalMemory *memory, u16 addr, const u8 val);

typedef enum NesRegion { NTSC, PAL, DENDY } NesRegion;
typedef enum NesMirroring {
  HORIZONTAL,
  VERTICAL,
  FOURSCREEN,
  SINGLE0,
  SINGLE1
} NesMirroring;

typedef struct Memory {
  u8  *content;
  size qty;
} Memory;

inline Memory Memory_new(size qty) {
  Memory mem = {
    (u8 *)calloc(qty, sizeof(u8)),
    qty,
  };

  if (!mem.content) {
    mem.content = NULL;
    mem.qty     = 0;
  }

  return mem;
}

inline void Memory_dump(Memory *mem) {
  if (mem) {
    if (mem->content) {
      free(mem->content);
      mem->content = NULL;
    }

    mem->qty = 0;
  }
}

typedef u8 raw_frame[61440];

#endif