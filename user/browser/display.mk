WPE_OBJECTS := build/browser/wpe/view-backend.o build/browser/wpe/alloc.o
$(WPE_OBJECTS): build/browser/wpe/%.o: third_party/libwpe/src/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -DWPE_COMPILATION -c $< -o $@
build/browser/display.o build/browser/raster.o build/browser/webpaint.o: build/browser/%.o: user/browser/%.c
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -DWPE_COMPILATION -Ithird_party/libwpe/include -c $< -o $@
build/browser.elf build/browser/probe.elf: build/browser/display.o $(WPE_OBJECTS)
build/browser/probe.elf: build/browser/raster.o
build/webpaint.elf: build/browser/webpaint.o build/browser/runtime.o build/browser/threads.o build/browser/context.o $(TEXT_RUNTIME) build/browser/libengine.a build/browser/libfoundation.a build/tls/platform.o build/tls/runtime.o build/tls/libmbedtls.a build/browser/libports.a
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include $(WPE_OBJECTS:.o=.d) build/browser/display.d build/browser/webpaint.d build/browser/raster.d
