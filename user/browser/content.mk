QJS_OBJ := $(addprefix build/browser/quickjs/,quickjs.o libregexp.o libunicode.o cutils.o dtoa.o)
$(QJS_OBJ): build/browser/quickjs/%.o: third_party/quickjs/%.c user/browser/content.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -D__wyzar__ -DCONFIG_VERSION='"2026-06-04"' -c $< -o $@
build/browser/script.o: user/browser/script.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) -D__wyzar__ -c $< -o $@
# WebKit IPC uses the same target SDK as the reader. Keep its C++23
# implementation behind the fixed-size page event interface.
PAGE_IPC := build/browser/wk/page_ipc.o build/browser/wk/Encoder.o build/browser/wk/Decoder.o
build/browser/wk/page_ipc.o: user/browser/page_ipc.cpp
build/browser/wk/Encoder.o: $(WK_ROOT)/WebKit/Platform/IPC/Encoder.cpp
build/browser/wk/Decoder.o: $(WK_ROOT)/WebKit/Platform/IPC/Decoder.cpp
$(PAGE_IPC): user/browser/content.mk | check-webkit-sdk
	@mkdir -p $(@D)
	@$(WK_CXX) $(WK_FLAGS) -c $(firstword $(filter %.cpp,$^)) -o $@
-include $(PAGE_IPC:.o=.d)
build/browser.elf: $(PAGE_IPC)
CONTENT_RUNTIME := build/browser/runtime.o build/browser/threads.o build/browser/context.o build/browser/compat.o build/browser/glib_port.o build/tls/platform.o build/tls/runtime.o build/browser/libgraphics.a build/browser/libengine.a build/browser/libfoundation.a build/browser/libwyzar-cxx.a build/tls/libmbedtls.a
build/browser/wk/style.o: user/browser/style.cpp user/browser/content.mk | check-webkit-sdk
	@mkdir -p $(@D)
	@$(WK_CXX) $(WK_FLAGS) -c $< -o $@
-include build/browser/wk/style.d
build/browser/quickjs-content.elf: $(PAGE_IPC) build/browser/content.o build/browser/tree.o build/browser/wk/style.o build/browser/script.o $(QJS_OBJ) build/browser/wk/reader.o build/browser/libwebkit-reader.a $(CONTENT_RUNTIME)
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include $(QJS_OBJ:.o=.d) build/browser/script.d build/browser/content.d build/browser/tree.d

.PHONY: test-browser-content
test-browser-content: $(PAGE_IPC) $(QJS_OBJ) build/browser/wk/reader.o build/browser/wk/style.o build/browser/libwebkit-reader.a
	@mkdir -p .storage-test/browser
	$(CC) -g -O1 -I. -fsanitize=address,undefined -c user/browser/script.c -o .storage-test/browser/script.o
	$(CXX) -std=c++20 -g -no-pie -O1 -I. -fsanitize=address,undefined -Wl,--gc-sections tests/browser_content.cpp user/browser/tree.cpp .storage-test/browser/script.o $^ -o .storage-test/browser/content
	.storage-test/browser/content
