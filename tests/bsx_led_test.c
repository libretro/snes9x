/* Regression test for the Satellaview's ACCESS lamp.
 *
 * Runs a generated BS-X BIOS that copies a byte of WRAM to $2194, whose
 * bit 2 is the lamp, and checks that the frontend's LED interface is
 * told about each change of that bit, once.
 *
 * usage: bsx_led_test <core library> */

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
#define VALUE         0x0010      /* WRAM */
#define LED_ACCESS    0
#define LAMP          0x04
#define FRAMES        5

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
   void   (*run)(void);
   void  *(*get_memory_data)(unsigned);
} core;

static int failures;
static int led_state = -1;
static int led_calls;

static void set_led_state(int led, int state)
{
   if (led != LED_ACCESS)
      return;
   led_state = state;
   led_calls++;
}

static bool env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
      case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
         return true;
      case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
         *(const char**)data = "no_such_directory";
         return true;
      case RETRO_ENVIRONMENT_GET_LED_INTERFACE:
         ((struct retro_led_interface*)data)->set_led_state = set_led_state;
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
   CORE_SYM(run,                    "retro_run")
   CORE_SYM(get_memory_data,        "retro_get_memory_data")
}

static void check(bool ok, const char *what)
{
   printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
   if (!ok)
      failures++;
}

/* SEI : loop: LDA $10 : STA $2194 : BRA loop */
static void build_bios(unsigned char *image)
{
   static const unsigned char prog[8] = {
      0x78, 0xA5, VALUE, 0x8D, 0x94, 0x21, 0x80, 0xF9
   };
   memset(image, 0, IMAGE_SIZE);
   memcpy(image, prog, sizeof(prog));
   memcpy(image + 0x7FC0, "Satellaview BS-X     ", 21);
   image[0x7FFC] = 0x00;
   image[0x7FFD] = 0x80;
}

static void run_with(unsigned char value)
{
   int i;
   ((unsigned char*)core.get_memory_data(RETRO_MEMORY_SYSTEM_RAM))[VALUE]
      = value;
   led_calls = 0;
   for (i = 0; i < FRAMES; i++)
      core.run();
}

int main(int argc, char **argv)
{
   struct retro_game_info info;
   unsigned char *bios = (unsigned char*)malloc(IMAGE_SIZE);

   if (argc != 2 || !bios)
   {
      printf("usage: bsx_led_test <core library>\n");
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

   build_bios(bios);
   memset(&info, 0, sizeof(info));
   info.path = "./bios.sfc";
   info.data = bios;
   info.size = IMAGE_SIZE;
   if (!core.load_game(&info))
   {
      printf("load failed\n");
      return 1;
   }

   run_with(0);
   check(led_state == 0, "the lamp starts off");
   run_with(LAMP);
   check(led_state == 1 && led_calls == 1, "it is reported on, once");
   run_with(LAMP | 0x01);
   check(led_calls == 0, "other bits of the register are not reported");
   run_with(0x01);
   check(led_state == 0 && led_calls == 1, "it is reported off, once");

   core.unload_game();
   core.deinit();
   free(bios);
   printf("%s\n", failures ? "bsx_led_test FAILED" : "bsx_led_test passed");
   return failures ? 1 : 0;
}
