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

static const f64 PULSE_OUT[31] = {
  0.0,  0.01, 0.02, 0.03, 0.04, 0.06, 0.07, 0.08, 0.09, 0.1,  0.1,
  0.11, 0.12, 0.13, 0.14, 0.15, 0.16, 0.17, 0.17, 0.18, 0.19, 0.2,
  0.2,  0.21, 0.22, 0.22, 0.23, 0.24, 0.24, 0.25, 0.26,
};

static const f64 TND_OUT[203] = {
  0.0,  0.01, 0.01, 0.02, 0.03, 0.03, 0.04, 0.05, 0.05, 0.06, 0.06, 0.07, 0.08,
  0.08, 0.09, 0.1,  0.1,  0.11, 0.11, 0.12, 0.12, 0.13, 0.14, 0.14, 0.15, 0.15,
  0.16, 0.16, 0.17, 0.17, 0.18, 0.18, 0.19, 0.2,  0.2,  0.21, 0.21, 0.22, 0.22,
  0.23, 0.23, 0.24, 0.24, 0.25, 0.25, 0.26, 0.26, 0.26, 0.27, 0.27, 0.28, 0.28,
  0.29, 0.29, 0.3,  0.3,  0.31, 0.31, 0.32, 0.32, 0.32, 0.33, 0.33, 0.34, 0.34,
  0.35, 0.35, 0.35, 0.36, 0.36, 0.37, 0.37, 0.37, 0.38, 0.38, 0.39, 0.39, 0.39,
  0.4,  0.4,  0.41, 0.41, 0.41, 0.42, 0.42, 0.42, 0.43, 0.43, 0.43, 0.44, 0.44,
  0.45, 0.45, 0.45, 0.46, 0.46, 0.46, 0.47, 0.47, 0.47, 0.48, 0.48, 0.48, 0.49,
  0.49, 0.49, 0.5,  0.5,  0.5,  0.51, 0.51, 0.51, 0.52, 0.52, 0.52, 0.53, 0.53,
  0.53, 0.53, 0.54, 0.54, 0.54, 0.55, 0.55, 0.55, 0.56, 0.56, 0.56, 0.56, 0.57,
  0.57, 0.57, 0.58, 0.58, 0.58, 0.58, 0.59, 0.59, 0.59, 0.6,  0.6,  0.6,  0.6,
  0.61, 0.61, 0.61, 0.61, 0.62, 0.62, 0.62, 0.62, 0.63, 0.63, 0.63, 0.63, 0.64,
  0.64, 0.64, 0.64, 0.65, 0.65, 0.65, 0.65, 0.66, 0.66, 0.66, 0.66, 0.67, 0.67,
  0.67, 0.67, 0.68, 0.68, 0.68, 0.68, 0.68, 0.69, 0.69, 0.69, 0.69, 0.7,  0.7,
  0.7,  0.7,  0.7,  0.71, 0.71, 0.71, 0.71, 0.72, 0.72, 0.72, 0.72, 0.72, 0.73,
  0.73, 0.73, 0.73, 0.73, 0.74, 0.74, 0.74, 0.74,
};

#endif
