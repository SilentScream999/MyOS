GRAPHICS_INC = -Ithird_party/libepoxy/include -Ithird_party/libxkbcommon/include -Ithird_party/pixman/pixman
PIX_SRC := $(filter-out %/pixman-region.c,$(wildcard third_party/pixman/pixman/*.c))
PIX_OBJ := $(patsubst third_party/pixman/pixman/%.c,build/browser/pix/%.o,$(PIX_SRC))
XKB_OBJ := build/browser/xkb/keysym.o build/browser/xkb/keysym-utf.o build/browser/xkb/utf8.o
GL_OBJ := build/browser/softgl.o build/browser/gl_dispatch.o build/browser/graphics.o
$(PIX_OBJ): build/browser/pix/%.o: third_party/pixman/pixman/%.c user/browser/graphics.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(GRAPHICS_INC) -DUSE_SSE2 -DPIXMAN_NO_TLS -DPACKAGE=\"pixman\" -DHAVE_CONFIG_H -Iuser/browser/platform -c $< -o $@
$(XKB_OBJ): build/browser/xkb/%.o: third_party/libxkbcommon/src/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(GRAPHICS_INC) -Iuser/browser/platform -DHAVE_STRNDUP=1 -c $< -o $@
build/browser/gl_dispatch.o: third_party/libepoxy/gl_generated_dispatch.c
build/browser/softgl.o: user/browser/softgl.c
build/browser/graphics.o: user/browser/graphics.c
$(GL_OBJ):
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(GRAPHICS_INC) -c $< -o $@
build/browser/libgraphics.a: $(PIX_OBJ) $(XKB_OBJ) $(GL_OBJ)
	$(AR) rcs $@ $^
build/browser/display.o: PORT_C += $(GRAPHICS_INC)
build/browser.elf build/browser/probe.elf build/webpaint.elf: build/browser/libgraphics.a
-include $(PIX_OBJ:.o=.d) $(XKB_OBJ:.o=.d) $(GL_OBJ:.o=.d)
CAIRO_OBJ := $(patsubst third_party/cairo/src/%.c,build/browser/cairo/%.o,$(wildcard third_party/cairo/src/*.c))
$(CAIRO_OBJ): build/browser/cairo/%.o: third_party/cairo/src/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(GRAPHICS_INC) -Ithird_party/cairo/src -DHAVE_CONFIG_H -c $< -o $@
build/browser/libcairo.a: $(CAIRO_OBJ)
	$(AR) rcs $@ $^
-include $(CAIRO_OBJ:.o=.d)
build/browser/scale.o: user/browser/scale.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(GRAPHICS_INC) -Ithird_party/cairo/src -c $< -o $@
build/browser.elf build/browser/probe.elf: build/browser/scale.o build/browser/libcairo.a
-include build/browser/scale.d
MATH_OBJ := $(patsubst third_party/musl/%.c,build/browser/math/%.o,$(wildcard third_party/musl/*.c))
$(MATH_OBJ): build/browser/math/%.o: third_party/musl/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -Dhidden= -Ithird_party/musl -ffp-contract=off -c $< -o $@
build/browser/libgraphics.a: $(MATH_OBJ)
-include $(MATH_OBJ:.o=.d)
