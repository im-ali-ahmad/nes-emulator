#include "../core/cartridge/cartridge.h"

#include <stdio.h>

size NES_ROM_SIZE    = 0x4010;
u8   NES_ROM[0x4010] = {
  0x4E,
  0x45,
  0x53,
  0x1A,
  0x01,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
  0x00,
};

static void log_memory(const char *name, const Memory *memory) {
  printf(
    "  %-12s %zu bytes (%.2f KiB)\n",
    name,
    memory->qty,
    (double)memory->qty / 1024.0
  );
}

static void
log_memory_group(const char *name, const private_NesMemory *memory) {
  printf("\n%s:\n", name);

  log_memory("ROM", &memory->rom);
  log_memory("RAM", &memory->ram);
  log_memory("NVRAM", &memory->nvram);
}

void NesCartridge_log(NesCartridge *cart) {
  if (!cart) {
    printf("Cartridge: NULL\n");
    return;
  }

  printf("\n========== NES CARTRIDGE ==========\n");

  printf("Format:       %s\n", cart->nes2 ? "NES 2.0" : "iNES 1.0");
  printf("Mapper ID:    %u\n", cart->mapper_id);
  printf("Submapper:    %u\n", cart->submapper_id);

  printf(
    "Mirroring:    %s\n",
    cart->mirror == HORIZONTAL   ? "Horizontal"
    : cart->mirror == VERTICAL   ? "Vertical"
    : cart->mirror == FOURSCREEN ? "Four-screen"
                                 : "Unknown"
  );

  printf(
    "Region:       %s\n",
    cart->region == NTSC    ? "NTSC"
    : cart->region == PAL   ? "PAL"
    : cart->region == DENDY ? "Dendy"
                            : "Unknown"
  );

  printf("Battery:      %s\n", cart->battery ? "Yes" : "No");
  printf("Trainer:      %s\n", cart->has_trainer ? "Yes" : "No");

  printf("\nTrainer:\n");
  log_memory("Data", &cart->trainer);

  log_memory_group("PRG", &cart->prg);
  log_memory_group("CHR", &cart->chr);

  printf("\nMapper:       %s\n", cart->mapper ? "Initialized" : "NULL");

  printf("===================================\n\n");
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s <rom-file>\n", argv[0]);
    return 1;
  }

  FILE *file = fopen(argv[1], "rb");

  if (!file) {
    perror("Failed to open ROM");
    return 1;
  }

  if (fseek(file, 0, SEEK_END) != 0) {
    perror("Failed to seek ROM");
    fclose(file);
    return 1;
  }

  long file_size = ftell(file);

  if (file_size <= 0) {
    fprintf(stderr, "Invalid ROM file size.\n");
    fclose(file);
    return 1;
  }

  rewind(file);
  u8 *rom_data = malloc((size_t)file_size);

  if (!rom_data) {
    perror("Failed to allocate ROM buffer");
    fclose(file);
    return 1;
  }

  if (fread(rom_data, 1, (size_t)file_size, file) != (size_t)file_size) {
    fprintf(stderr, "Failed to read ROM file.\n");
    free(rom_data);
    fclose(file);
    return 1;
  }

  fclose(file);
  const char *error = NULL;

  NesCartridge *cart =
    NesCartridge_build((Memory){rom_data, (size_t)file_size}, &error);

  free(rom_data);

  if (error) {
    fprintf(stderr, "%s\n", error);
    free((void *)error);
    return 1;
  }

  if (!cart) {
    fprintf(stderr, "Cartridge construction failed.\n");
    return 1;
  }

  NesCartridge_log(cart);
  NesCartridge_dump(cart);
  return 0;
}