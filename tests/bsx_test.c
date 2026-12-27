/* Regression test for loading the BS-X (Satellaview).
 *
 * Generates a BS-X BIOS and memory packs whose code leaves a mark in
 * WRAM, so each load shows which of the two was started.
 *
 * - The BIOS on its own gets a blank memory pack, which reads $FF.
 * - Programming the pack changes the byte it addresses and no other.
 * - Files beside the content are found for subsystem loads.
 * - A BIOS loaded together with a memory pack is the one that runs.
 * - The BS-X subsystem lists the save memory of both slots, and the
 *   pack's flash is exposed, only while a BS-X game is loaded.
 * - Packs without a program header, such as erased ones, are accepted
 *   next to a BIOS and keep their contents, also after a reset.
 *
 * usage: bsx_test <core library> */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "libretro.h"

#define IMAGE_SIZE    0x100000
#define COPIER_HEADER 512
#define MARK          0x0010      /* WRAM */
#define MARK_BIOS     0x42
#define MARK_PACK     0x99
#define FRAMES        5

#define TYPE_MULTI_CART 0x1105
#define ST_BIOS_SIZE    0x40000
#define ST_CART_SIZE    0x80000
#define ST_BIOS_FILE    "STBIOS.bin"
#define TYPE_BSX        0x1101
#define MEMORY_BSX_PACK ((7 << 8) | RETRO_MEMORY_SAVE_RAM)
static struct
{
   void   (*set_environment)(retro_environment_t);
   void   (*set_video_refresh)(retro_video_refresh_t);
   void   (*set_audio_sample)(retro_audio_sample_t);
   void   (*set_audio_sample_batch)(retro_audio_sample_batch_t);
   void   (*set_input_poll)(retro_input_poll_t);
   void   (*set_input_state)(retro_input_state_t);
   void   (*init)(void);
   void   (*deinit)(void);
   bool   (*load_game)(const struct retro_game_info*);
   bool   (*load_game_special)(unsigned, const struct retro_game_info*,
         size_t);
   void   (*unload_game)(void);
   void   (*reset)(void);
   void   (*run)(void);
   void  *(*get_memory_data)(unsigned);
   size_t (*get_memory_size)(unsigned);
} core;

static int failures;

static bool bsx_listed;

static void check_subsystems(const struct retro_subsystem_info *info)
{
   for (; info->ident; info++)
   {
      if (strcmp(info->ident, "bsx"))
         continue;
      bsx_listed = info->id == TYPE_BSX && info->num_roms == 2
         && info->roms[0].num_memory == 1
         && info->roms[0].memory[0].type == RETRO_MEMORY_SAVE_RAM
         && info->roms[1].num_memory == 1
         && info->roms[1].memory[0].type == MEMORY_BSX_PACK;
   }
}

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
   va_list args;
   if (level < RETRO_LOG_ERROR)
      return;
   va_start(args, fmt);
   printf("core: ");
   vprintf(fmt, args);
   va_end(args);
}

static bool env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
      case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
         return true;
      case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
         ((struct retro_log_callback*)data)->log = log_cb;
         return true;
      case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
         *(const char**)data = "no_such_directory";
         return true;
      case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
         check_subsystems((const struct retro_subsystem_info*)data);
         return true;
      default:
         break;
   }
   return false;
}

static void video_cb(const void *data, unsigned width, unsigned height,
      size_t pitch)
{
   (void)data; (void)width; (void)height; (void)pitch;
}

static void audio_cb(int16_t left, int16_t right)
{
   (void)left; (void)right;
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
   (void)data;
   return frames;
}

static void input_poll_cb(void) { }

static int16_t input_state_cb(unsigned port, unsigned device,
      unsigned index, unsigned id)
{
   (void)port; (void)device; (void)index; (void)id;
   return 0;
}

/* dlsym() hands back an object pointer; C89 has no cast from it to a
 * function pointer, so store it through the pointer's own bytes. */
static void core_sym(void *lib, const char *name, void *dst)
{
#ifdef _WIN32
   FARPROC sym = GetProcAddress((HMODULE)lib, name);
#else
   void *sym   = dlsym(lib, name);
#endif
   if (!sym)
   {
      printf("missing symbol %s\n", name);
      exit(1);
   }
   memcpy(dst, &sym, sizeof(sym));
}

#define CORE_SYM(field, name) core_sym(lib, name, &core.field);

static void core_open(const char *path)
{
#ifdef _WIN32
   void *lib = (void*)LoadLibraryA(path);
#else
   void *lib = dlopen(path, RTLD_NOW);
#endif
   if (!lib)
   {
      printf("cannot load %s\n", path);
      exit(1);
   }
   CORE_SYM(set_environment,        "retro_set_environment")
   CORE_SYM(set_video_refresh,      "retro_set_video_refresh")
   CORE_SYM(set_audio_sample,       "retro_set_audio_sample")
   CORE_SYM(set_audio_sample_batch, "retro_set_audio_sample_batch")
   CORE_SYM(set_input_poll,         "retro_set_input_poll")
   CORE_SYM(set_input_state,        "retro_set_input_state")
   CORE_SYM(init,                   "retro_init")
   CORE_SYM(deinit,                 "retro_deinit")
   CORE_SYM(load_game,              "retro_load_game")
   CORE_SYM(load_game_special,      "retro_load_game_special")
   CORE_SYM(unload_game,            "retro_unload_game")
   CORE_SYM(reset,                  "retro_reset")
   CORE_SYM(run,                    "retro_run")
   CORE_SYM(get_memory_data,        "retro_get_memory_data")
   CORE_SYM(get_memory_size,        "retro_get_memory_size")
}

static void check(bool ok, const char *what)
{
   printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
   if (!ok)
      failures++;
}

/* SEI : LDA #mark : STA $10 : BRA * */
static void put_program(unsigned char *image, unsigned char mark)
{
   image[0] = 0x78;
   image[1] = 0xA9;
   image[2] = mark;
   image[3] = 0x85;
   image[4] = MARK;
   image[5] = 0x80;
   image[6] = 0xFE;
   image[0x7FFC] = 0x00;
   image[0x7FFD] = 0x80;
}

static void build_bios(unsigned char *image)
{
   memset(image, 0, IMAGE_SIZE);
   put_program(image, MARK_BIOS);
   memcpy(image + 0x7FC0, "Satellaview BS-X     ", 21);
}

static void build_pack(unsigned char *image)
{
   memset(image, 0xFF, IMAGE_SIZE);
   put_program(image, MARK_PACK);
   memcpy(image + 0x7FC0, "TEST PACK       ", 16);
   image[0x7FD0] = 0xFF;            /* blocks used */
   image[0x7FD5] = 0x80;            /* starts left */
   image[0x7FD6] = 0x10;            /* month */
   image[0x7FD7] = 0x00;            /* day */
   image[0x7FD8] = 0x20;            /* LoROM */
   image[0x7FDA] = 0x33;            /* maker */
}

static void set_game(struct retro_game_info *info, const char *path,
      const unsigned char *data, size_t size)
{
   memset(info, 0, sizeof(*info));
   info->path = path;
   info->data = data;
   info->size = size;
}

static unsigned char run_mark(void)
{
   int i;
   for (i = 0; i < FRAMES; i++)
      core.run();
   return ((unsigned char*)core.get_memory_data(
            RETRO_MEMORY_SYSTEM_RAM))[MARK];
}

/* Both images carry a copier header, which the core has to skip */
static bool load_pair(const unsigned char *bios, const unsigned char *pack)
{
   struct retro_game_info info[2];
   set_game(&info[0], "./bios.sfc", bios, COPIER_HEADER + IMAGE_SIZE);
   set_game(&info[1], "./pack.bs",  pack, COPIER_HEADER + IMAGE_SIZE);
   return core.load_game_special(TYPE_BSX, info, 2);
}

static void test_blank_pack(const unsigned char *bios)
{
   struct retro_game_info info;
   const unsigned char *flash;
   size_t i = 0;

   set_game(&info, "./bios.sfc", bios, IMAGE_SIZE);
   check(core.load_game(&info), "BIOS alone loads");
   flash = (const unsigned char*)core.get_memory_data(RETRO_MEMORY_ROM);
   if (core.get_memory_size(RETRO_MEMORY_ROM) == IMAGE_SIZE)
      while (i < IMAGE_SIZE && flash[i] == 0xFF)
         i++;
   check(i == IMAGE_SIZE, "its memory pack is erased to $FF");
   check(run_mark() == MARK_BIOS, "BIOS alone runs");
   core.unload_game();
}

/* Program one byte in the pack's second bank, with the command in its first */
static void test_program_byte(unsigned char *image)
{
   static const unsigned char prog[] = {
      0x78,                         /* SEI */
      0xA9, 0x80,                   /* LDA #$80 */
      0x8F, 0x00, 0x50, 0x0C,       /* STA $0C5000  map the flash */
      0x8F, 0x00, 0x50, 0x0E,       /* STA $0E5000  apply */
      0xA9, 0x40,                   /* LDA #$40 */
      0x8F, 0x00, 0x00, 0xC0,       /* STA $C00000  program a byte */
      0xA9, 0x12,                   /* LDA #$12 */
      0x8F, 0x00, 0x00, 0xC1,       /* STA $C10000  its value */
      0xA9, 0x70,                   /* LDA #$70 */
      0x8F, 0x00, 0x00, 0xC0,       /* STA $C00000  read the status */
      0xA9, MARK_BIOS,              /* LDA #mark */
      0x85, MARK,                   /* STA $10 */
      0x80, 0xFE                    /* BRA * */
   };
   struct retro_game_info info;
   const unsigned char *flash;
   size_t i, wrong = 0;

   build_bios(image);
   memcpy(image, prog, sizeof(prog));
   set_game(&info, "./bios.sfc", image, IMAGE_SIZE);
   check(core.load_game(&info) && run_mark() == MARK_BIOS,
         "BIOS programs a byte of the pack");
   flash = (const unsigned char*)core.get_memory_data(RETRO_MEMORY_ROM);
   for (i = 0; i < IMAGE_SIZE; i++)
      if (flash[i] != (i == 0x10000 ? 0x12 : 0xFF))
         wrong++;
   check(!wrong, "only that byte changed");
   core.unload_game();
}

static void test_content_directory(unsigned char *image)
{
   struct retro_game_info info[2];
   bool written = false;
   FILE *file   = fopen(ST_BIOS_FILE, "wb");

   memset(image, 0, IMAGE_SIZE);
   put_program(image, 0x77);
   memcpy(image, "BANDAI SFC-ADX", 14);
   memcpy(image + 0x10, "SFC-ADX BACKUP", 14);
   if (file)
   {
      written = fwrite(image, 1, ST_BIOS_SIZE, file) == ST_BIOS_SIZE;
      fclose(file);
   }
   check(written, "wrote " ST_BIOS_FILE);

   memset(image, 0, IMAGE_SIZE);
   memcpy(image, "BANDAI SFC-ADX", 14);
   memcpy(image + 0x10, "TEST CART     ", 14);
   set_game(&info[0], "./a.st", image, ST_CART_SIZE);
   set_game(&info[1], "./b.st", image, ST_CART_SIZE);
   check(core.load_game_special(TYPE_MULTI_CART, info, 2),
         "subsystem load finds a BIOS beside the content");
   core.unload_game();
   remove(ST_BIOS_FILE);
}

static void test_pair(const unsigned char *bios, unsigned char *pack)
{
   build_pack(pack + COPIER_HEADER);
   check(load_pair(bios, pack), "BIOS and pack load");
   check(run_mark() == MARK_BIOS, "the supplied BIOS runs");
   check(core.get_memory_size(MEMORY_BSX_PACK) == IMAGE_SIZE
         && !memcmp(core.get_memory_data(MEMORY_BSX_PACK),
            pack + COPIER_HEADER, IMAGE_SIZE), "the pack is exposed");
   core.unload_game();
}

static void test_regular_game(unsigned char *image)
{
   struct retro_game_info info;

   memset(image, 0, IMAGE_SIZE);
   put_program(image, 0x55);
   memcpy(image + 0x7FC0, "REGULAR GAME         ", 21);
   image[0x7FD5] = 0x20;
   image[0x7FD7] = 0x0A;
   set_game(&info, "./game.sfc", image, IMAGE_SIZE);
   check(core.load_game(&info), "regular game loads");
   check(run_mark() == 0x55, "regular game runs");
   check(!core.get_memory_size(MEMORY_BSX_PACK)
         && !core.get_memory_data(MEMORY_BSX_PACK),
         "a regular game exposes no pack");
   core.unload_game();
}

static void test_headerless_pack(const unsigned char *bios,
      unsigned char *pack)
{
   unsigned char *flash;

   /* Erased, except for data in a later block */
   memset(pack + COPIER_HEADER, 0xFF, IMAGE_SIZE);
   memset(pack + COPIER_HEADER + 0x80000, 0x5A, 0x20000);
   check(load_pair(bios, pack), "BIOS and headerless pack load");
   check(run_mark() == MARK_BIOS, "the BIOS runs with a headerless pack");
   flash = (unsigned char*)core.get_memory_data(MEMORY_BSX_PACK);
   check(flash && !memcmp(flash, pack + COPIER_HEADER, IMAGE_SIZE),
         "the headerless pack keeps its contents");
   if (flash)
   {
      core.reset();
      check(run_mark() == MARK_BIOS && !memcmp(flash, pack + COPIER_HEADER,
               IMAGE_SIZE), "and still does after a reset");
   }
   core.unload_game();
}

int main(int argc, char **argv)
{
   unsigned char *bios = (unsigned char*)calloc(1, COPIER_HEADER + IMAGE_SIZE);
   unsigned char *pack = (unsigned char*)calloc(1, COPIER_HEADER + IMAGE_SIZE);

   if (argc != 2 || !bios || !pack)
   {
      printf("usage: bsx_test <core library>\n");
      return 1;
   }

   core_open(argv[1]);
   core.set_environment(env_cb);
   core.set_video_refresh(video_cb);
   core.set_audio_sample(audio_cb);
   core.set_audio_sample_batch(audio_batch_cb);
   core.set_input_poll(input_poll_cb);
   core.set_input_state(input_state_cb);
   core.init();

   build_bios(bios + COPIER_HEADER);
   check(bsx_listed, "the BS-X subsystem is listed");
   /* First, as a normal load would set the directory */
   test_content_directory(pack);
   test_blank_pack(bios + COPIER_HEADER);
   test_program_byte(pack);
   test_pair(bios, pack);
   test_regular_game(pack);
   test_headerless_pack(bios, pack);
   core.deinit();

   free(bios);
   free(pack);
   printf("%s\n", failures ? "bsx_test FAILED" : "bsx_test passed");
   return failures ? 1 : 0;
}
