#include "../cartridge.h"

class Mapper {
protected:
  NesCartridge *cart;

  void change_mirror(NesMirroring mirror) {
    cart->mirror =
      cart->mirror == NesMirroring::FOURSCREEN ? cart->mirror : mirror;
  }

public:
  Mapper(NesCartridge *cartridge)
      : cart(cartridge) {}

  virtual ~Mapper() = default;

  virtual void read_cpu(u16 addr, u8 *val) = 0;
  virtual void write_cpu(u16 addr, u8 val) = 0;

  virtual void read_ppu(u16 addr, u8 *val) = 0;
  virtual void write_ppu(u16 addr, u8 val) = 0;

  virtual bool irqLine()        = 0;
  virtual void notifyScanline() = 0;
  virtual void latch(u8 val)    = 0;
};