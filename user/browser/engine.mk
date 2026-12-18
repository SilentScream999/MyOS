# Native GLib core and TrueType layout. No host library binaries.
ENGINE_INC = -Iuser/browser/platform -Ithird_party/glib -Ithird_party/glib/glib -Ithird_party/freetype/include -Ithird_party/harfbuzz/src
ENGINE_C = $(PORT_FLAGS) -std=gnu11 -DNDEBUG -D_GNU_SOURCE -MMD -MP
FT_MODULES = base/ftbase base/ftinit base/ftsystem base/ftdebug base/ftbitmap base/ftmm gzip/ftgzip sfnt/sfnt truetype/truetype smooth/smooth raster/raster
FT_OBJS := $(addprefix build/browser/ft/,$(addsuffix .o,$(FT_MODULES)))
GLIB_OBJS := $(patsubst third_party/glib/glib/%.c,build/browser/glib/%.o,$(filter-out %/gthread-posix.c,$(wildcard third_party/glib/glib/*.c)))
HB_OBJ = build/browser/harfbuzz.o
ENGINE_OBJS = $(GLIB_OBJS) $(FT_OBJS) $(HB_OBJ)
build/browser/ft/%.o: third_party/freetype/src/%.c user/browser/engine.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -Ithird_party/freetype/include -Ithird_party/zlib -DFT_CONFIG_OPTIONS_H='"user/browser/platform/ftoption.h"' -DFT2_BUILD_LIBRARY -DFT_CONFIG_MODULES_H='"user/browser/platform/ftmodule.h"' -c $< -o $@
build/browser/glib/%.o: third_party/glib/glib/%.c user/browser/engine.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(ENGINE_INC) -DGLIB_COMPILATION -DG_DISABLE_ASSERT -DG_DISABLE_CHECKS -DG_DISABLE_CAST_CHECKS -c $< -o $@
$(HB_OBJ): third_party/harfbuzz/src/harfbuzz.cc user/browser/engine.mk
	@mkdir -p $(@D)
	$(CXX) $(PORT_CXX) -DHB_LEAN -DHB_NO_AAT -DHB_NO_MT -DNDEBUG -MMD -MP -c $< -o $@
build/browser/libengine.a: $(ENGINE_OBJS)
	$(AR) rcs $@ $^
-include $(ENGINE_OBJS:.o=.d)

build/browser/selawik.o: assets/fonts/selawik/selawk.ttf
	@mkdir -p $(@D)
	cd assets/fonts/selawik && $(LD) -r -b binary -m elf_x86_64 selawk.ttf -o $(abspath $@)
	objcopy --rename-section .data=.rodata,alloc,load,readonly,data,contents $@
TEXT_RUNTIME := build/browser/selawik.o build/browser/font.o build/browser/glib_port.o build/browser/compat.o
build/browser/font.o build/browser/glib_port.o build/browser/compat.o: build/browser/%.o: user/browser/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(ENGINE_INC) -c $< -o $@
build/browser.elf build/browser/probe.elf: $(TEXT_RUNTIME) build/browser/libengine.a
build/browser/glib-probe.o: tests/browser_glib_probe.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(ENGINE_INC) -c $< -o $@
build/browser/probe.elf: build/browser/glib-probe.o
-include build/browser/font.d build/browser/glib_port.d build/browser/compat.d build/browser/glib-probe.d
