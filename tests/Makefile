# Regression tests for the libretro core. "make check" builds them and
# runs them against CORE.

CORE   ?= ../libretro/snes9x_libretro.so
CFLAGS ?= -O2
CFLAGS += -std=c89 -Wall -Wextra -Werror -Wdeclaration-after-statement -I../libretro

ifeq ($(OS),Windows_NT)
   EXE := .exe
else ifneq ($(findstring mingw,$(CC)),)
   EXE := .exe
else
   LIBS := -ldl
endif

TESTS := overclock_test$(EXE) dsp1_test$(EXE) dsp4_test$(EXE) bsx_led_test$(EXE)

all: $(TESTS)

%$(EXE): %.c
	$(CC) $(CFLAGS) -o $@ $< $(LIBS)

check: all
	./overclock_test$(EXE) $(CORE)
	./dsp1_test$(EXE) $(CORE)
	./dsp4_test$(EXE) $(CORE)
	./bsx_led_test$(EXE) $(CORE)

clean:
	rm -f overclock_test overclock_test.exe dsp1_test dsp1_test.exe dsp4_test dsp4_test.exe bsx_led_test bsx_led_test.exe

.PHONY: all check clean
