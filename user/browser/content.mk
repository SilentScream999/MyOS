QJS_OBJ := $(addprefix build/browser/quickjs/,quickjs.o libregexp.o libunicode.o cutils.o dtoa.o)
$(QJS_OBJ): build/browser/quickjs/%.o: third_party/quickjs/%.c user/browser/content.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -D__wyzar__ -DCONFIG_VERSION='"2026-06-04"' -c $< -o $@
build/browser/script.o: user/browser/script.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -D__wyzar__ -c $< -o $@
CONTENT_RUNTIME := build/browser/runtime.o build/browser/threads.o build/browser/context.o build/browser/compat.o build/browser/glib_port.o build/tls/platform.o build/tls/runtime.o build/browser/libgraphics.a build/browser/libengine.a build/browser/libfoundation.a build/browser/libwyzar-cxx.a build/tls/libmbedtls.a
build/browser/wk/style.o: user/browser/style.cpp user/browser/content.mk | check-webkit-sdk
	@mkdir -p $(@D)
	@$(WK_CXX) $(WK_FLAGS) -c $< -o $@
-include build/browser/wk/style.d
build/webcontent.elf: build/browser/content.o build/browser/tree.o build/browser/wk/style.o build/browser/script.o $(QJS_OBJ) build/browser/wk/reader.o build/browser/libwebkit-reader.a $(CONTENT_RUNTIME)
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include $(QJS_OBJ:.o=.d) build/browser/script.d build/browser/content.d

.PHONY: test-browser-content
test-browser-content: $(QJS_OBJ) build/browser/wk/reader.o build/browser/wk/style.o build/browser/libwebkit-reader.a
	@mkdir -p .storage-test/browser
	$(CC) -g -O1 -I. -fsanitize=address,undefined -c user/browser/script.c -o .storage-test/browser/script.o
	$(CXX) -std=c++20 -g -no-pie -O1 -I. -fsanitize=address,undefined -Wl,--gc-sections tests/browser_content.cpp user/browser/tree.cpp .storage-test/browser/script.o $^ -o .storage-test/browser/content
	.storage-test/browser/content
