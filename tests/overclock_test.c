/* Regression test for the "Reduce Slowdown" CPU overclock.
 *
 * Runs a generated ROM whose main loop increments a WRAM word, and
 * counts loop iterations per frame through the libretro API.
 *
 * usage: overclock_test <core library> */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "libretro.h"

#define ROM_SIZE      0x40000
#define STEADY_FRAME  6

static const char *oc_value   = "disabled";
static bool        oc_updated = false;
static int         failures   = 0;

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
   void   (*unload_game)(void);
   void   (*reset)(void);
   void   (*run)(void);
   void  *(*get_memory_data)(unsigned);
} core;

static bool env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
      case RETRO_ENVIRONMENT_GET_VARIABLE:
      {
         struct retro_variable *var = (struct retro_variable*)data;
         if (var->key && !strcmp(var->key, "snes9x_overclock_cycles"))
         {
            var->value = oc_value;
            return true;
         }
         var->value = NULL;
         return false;
      }
      case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
         *(bool*)data = oc_updated;
         oc_updated   = false;
         return true;
      case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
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
   CORE_SYM(unload_game,            "retro_unload_game")
   CORE_SYM(reset,                  "retro_reset")
   CORE_SYM(run,                    "retro_run")
   CORE_SYM(get_memory_data,        "retro_get_memory_data")
}

/* LoROM image. The slow one loops in bank $00; the fast one sets
 * MEMSEL and loops in bank $80, where fetches run at FastROM speed. */
static void rom_build(unsigned char *rom, int fast)
{
   static const unsigned char boot_fast[12] = {
      0x78,                   /* SEI          */
      0x18, 0xFB,             /* CLC : XCE    */
      0xA9, 0x01,             /* LDA #$01     */
      0x8D, 0x0D, 0x42,       /* STA $420D    */
      0x5C, 0x10, 0x80, 0x80  /* JML $808010  */
   };
   static const unsigned char boot_slow[12] = {
      0x78,                         /* SEI          */
      0x18, 0xFB,                   /* CLC : XCE    */
      0xEA, 0xEA, 0xEA, 0xEA, 0xEA, /* NOP x5       */
      0x5C, 0x10, 0x80, 0x00        /* JML $008010  */
   };
   static const unsigned char loop[7] = {
      0xC2, 0x20,             /* REP #$20     */
      0xEE, 0x00, 0x00,       /* INC $0000    */
      0x80, 0xFB              /* BRA -5       */
   };
   unsigned char *hdr = rom + 0x7FC0;
   unsigned sum       = 0;
   unsigned i;

   memset(rom, 0xFF, ROM_SIZE);
   memcpy(rom, fast ? boot_fast : boot_slow, 12);
   memcpy(rom + 0x10, loop, sizeof(loop));
   memcpy(hdr, "OVERCLOCK TEST       ", 21);
   hdr[0x15] = fast ? 0x30 : 0x20;
   hdr[0x16] = 0x00;
   hdr[0x17] = 0x08;
   hdr[0x18] = 0x00;
   hdr[0x19] = 0x01;
   hdr[0x1A] = 0x33;
   hdr[0x1B] = 0x00;
   /* Every vector points at $8000 */
   for (i = 0x7FE0; i < 0x8000; i += 2)
   {
      rom[i]     = 0x00;
      rom[i + 1] = 0x80;
   }
   hdr[0x1C] = 0xFF;
   hdr[0x1D] = 0xFF;
   hdr[0x1E] = 0x00;
   hdr[0x1F] = 0x00;
   for (i = 0; i < ROM_SIZE; i++)
      sum += rom[i];
   sum      &= 0xFFFF;
   hdr[0x1E] = (unsigned char)(sum & 0xFF);
   hdr[0x1F] = (unsigned char)(sum >> 8);
   hdr[0x1C] = (unsigned char)((sum ^ 0xFFFF) & 0xFF);
   hdr[0x1D] = (unsigned char)((sum ^ 0xFFFF) >> 8);
}

static unsigned char *wram;

/* Loop iterations of the next frame */
static unsigned frame(void)
{
   unsigned before = wram[0] | (wram[1] << 8);
   core.run();
   return ((wram[0] | (wram[1] << 8)) - before) & 0xFFFF;
}

static unsigned steady(void)
{
   unsigned n = 0;
   int i;
   for (i = 0; i < STEADY_FRAME; i++)
      n = frame();
   return n;
}

static void game_load(int fast, const char *setting)
{
   static unsigned char rom[ROM_SIZE];
   struct retro_game_info info;

   rom_build(rom, fast);
   memset(&info, 0, sizeof(info));
   info.data  = rom;
   info.size  = ROM_SIZE;
   oc_value   = setting;
   oc_updated = false;
   if (!core.load_game(&info))
   {
      printf("retro_load_game failed\n");
      exit(1);
   }
   wram = (unsigned char*)core.get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
}

static void setting_change(const char *setting)
{
   oc_value   = setting;
   oc_updated = true;
}

static void check(int ok, const char *what, int fast, const char *setting,
      unsigned got, unsigned want)
{
   if (!ok)
      failures++;
   printf("%s  %-34s %s %-10s got %5u want %5u\n", ok ? "ok  " : "FAIL",
         what, fast ? "fast" : "slow", setting, got, want);
}

static int close_to(unsigned a, unsigned b)
{
   return (a > b ? a - b : b - a) <= 2;
}

int main(int argc, char **argv)
{
   static const char *settings[3] = { "light", "compatible", "max" };
   unsigned stock_first[2], stock_reset[2], stock_steady[2];
   unsigned oc_steady[2];
   int fast, s;

   if (argc < 2)
   {
      printf("usage: %s <core library>\n", argv[0]);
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

   for (fast = 0; fast < 2; fast++)
   {
      game_load(fast, "disabled");
      stock_first[fast]  = frame();
      stock_steady[fast] = steady();
      core.reset();
      stock_reset[fast]  = frame();
      core.unload_game();
   }

   for (s = 0; s < 3; s++)
   {
      for (fast = 0; fast < 2; fast++)
      {
         unsigned n;

         /* The frame after power-on or reset runs at stock timing */
         game_load(fast, settings[s]);
         n = frame();
         check(n == stock_first[fast], "first frame after load",
               fast, settings[s], n, stock_first[fast]);
         oc_steady[fast] = steady();
         check(oc_steady[fast] > stock_steady[fast], "overclock takes effect",
               fast, settings[s], oc_steady[fast], stock_steady[fast] + 1);
         core.reset();
         n = frame();
         check(n == stock_reset[fast], "first frame after reset",
               fast, settings[s], n, stock_reset[fast]);
         n = steady();
         check(close_to(n, oc_steady[fast]), "overclock returns after reset",
               fast, settings[s], n, oc_steady[fast]);

         /* Turning the option off and on mid-game */
         setting_change("disabled");
         n = steady();
         check(close_to(n, stock_steady[fast]), "switched off mid-game",
               fast, settings[s], n, stock_steady[fast]);
         setting_change(settings[s]);
         n = steady();
         check(close_to(n, oc_steady[fast]), "switched on mid-game",
               fast, settings[s], n, oc_steady[fast]);
         core.unload_game();
      }

      /* FastROM is never slower than SlowROM, and with one cycle
       * length for every access the two run alike. */
      check(oc_steady[1] >= oc_steady[0], "fast bank not slower than slow",
            1, settings[s], oc_steady[1], oc_steady[0]);
      if (!strcmp(settings[s], "max"))
         check(close_to(oc_steady[1], oc_steady[0]), "fast and slow bank alike",
               1, settings[s], oc_steady[1], oc_steady[0]);
   }

   core.deinit();

   if (failures)
   {
      printf("%d check(s) failed\n", failures);
      return 1;
   }
   printf("all checks passed\n");
   return 0;
}
