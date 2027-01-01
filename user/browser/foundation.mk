# Static GObject, GIO streams, and data embedded in ICU common.
build/browser/glib/glib-init.o build/browser/glib/gstrfuncs.o: ENGINE_C += -include user/browser/platform/ascii.h
build/browser/glib/glib-init.o build/browser/glib/gstrfuncs.o: user/browser/platform/ascii.h
FOUNDATION_INC = $(ENGINE_INC) -Ithird_party/glib/gio -Ithird_party/glib/gmodule -Ithird_party/libffi/include -Ithird_party/icu/source/common
ICU_FLAGS = -DU_STATIC_IMPLEMENTATION -DU_COMMON_IMPLEMENTATION -DUCONFIG_NO_FILE_IO=1 -DUCONFIG_NO_CONVERSION=1 -DUCONFIG_NO_BREAK_ITERATION=1 -DUCONFIG_NO_FORMATTING=1 -DUCONFIG_NO_COLLATION=1 -DUCONFIG_NO_REGULAR_EXPRESSIONS=1 -DUCONFIG_NO_TRANSLITERATION=1 -DUCONFIG_NO_SERVICE=1 -DUCONFIG_NO_NORMALIZATION=1
GO_SRC := $(filter-out %/gobjectnotifyqueue.c,$(wildcard third_party/glib/gobject/*.c third_party/glib/gio/*.c))
GO_OBJ := $(patsubst third_party/glib/%.c,build/browser/%.o,$(GO_SRC))
ICU_OBJ := $(patsubst third_party/icu/source/common/%.cpp,build/browser/icu/%.o,$(wildcard third_party/icu/source/common/*.cpp))
FFI_OBJ := $(addprefix build/browser/ffi/,prep_cif.o types.o x86/ffi64.o x86/ffiw64.o x86/unix64.o x86/win64.o)
FOUNDATION_OBJ := $(GO_OBJ) $(ICU_OBJ) $(FFI_OBJ)
$(GO_OBJ): build/browser/%.o: third_party/glib/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -DG_DISABLE_ASSERT -DG_DISABLE_CHECKS -DG_DISABLE_CAST_CHECKS -DGOBJECT_COMPILATION -DGIO_COMPILATION -c $< -o $@
$(ICU_OBJ): build/browser/icu/%.o: third_party/icu/source/common/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(PORT_CXX) $(ICU_FLAGS) -Ithird_party/icu/source/common -DNDEBUG -MMD -MP -c $< -o $@
FFI_C = $(ENGINE_C) -Ithird_party/libffi/include -Ithird_party/libffi
build/browser/ffi/%.o: third_party/libffi/src/%.c
	@mkdir -p $(@D)
	$(CC) $(FFI_C) -c $< -o $@
build/browser/ffi/%.o: third_party/libffi/src/%.S
	@mkdir -p $(@D)
	$(CC) $(FFI_C) -c $< -o $@
build/browser/libfoundation.a: $(FOUNDATION_OBJ)
	$(AR) rcs $@ $^
build/browser.elf build/browser/probe.elf: build/browser/libfoundation.a
-include $(FOUNDATION_OBJ:.o=.d)

build/browser/page_stream.o: user/browser/page_stream.c
build/browser/channel.o: user/browser/channel.c
build/browser/foundation_probe.o: tests/browser_foundation.c
build/browser/page_stream.o build/browser/channel.o build/browser/foundation_probe.o:
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) $(ICU_FLAGS) -c $< -o $@
build/browser/frame.o: tests/browser_child.c
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -target x86_64-elf -nostdlibinc -Iuser/browser/freestanding -Iuser/tls/libc -c $< -o $@
build/browser/frame.elf: build/browser/frame.o
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
build/browser.elf build/browser/probe.elf: build/browser/page_stream.o build/browser/channel.o
build/browser/probe.elf: build/browser/foundation_probe.o
test-browser-runtime: build/browser/frame.elf
-include build/browser/page_stream.d build/browser/channel.d build/browser/foundation_probe.d build/browser/frame.d
build/browser/font.o: ENGINE_C += $(ICU_FLAGS) -Ithird_party/icu/source/common

.PHONY: test-browser-ipc
test-browser-ipc:
	@mkdir -p .storage-test/browser
	$(CXX) -I. -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/browser_ipc_test.cpp -o .storage-test/browser/ipc-test
	.storage-test/browser/ipc-test
	$(CXX) -I. -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/browser_passive_policy_test.cpp -o .storage-test/browser/passive-policy-test
	.storage-test/browser/passive-policy-test
	$(CXX) -I. -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all tests/browser_script_grants.cpp -o .storage-test/browser/script-grants-test
	.storage-test/browser/script-grants-test </dev/null
	$(CXX) -I. -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/browser_blur_test.cpp -o .storage-test/browser/blur-test
	.storage-test/browser/blur-test
	$(CC) -I. -Ithird_party/zlib -O1 -g -fsanitize=address,undefined -c user/browser/document_decode.c -o .storage-test/browser/document-decode-test.o
	$(CC) -I. -Ithird_party/libwebp -Ithird_party/libpng -idirafter user/browser/sdk -Ithird_party/zlib -O1 -g -ffunction-sections -fsanitize=address,undefined -c user/browser/media.c -o .storage-test/browser/media-test.o
	$(CXX) -I. -Ithird_party/zlib -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/browser_document_test.cpp .storage-test/browser/document-decode-test.o -Wl,--gc-sections .storage-test/browser/media-test.o -l:libz.so.1 -o .storage-test/browser/document-test
	.storage-test/browser/document-test
test-browser-runtime: test-browser-ipc

$(FOUNDATION_OBJ) build/browser/font.o build/browser/page_stream.o build/browser/channel.o \
  build/browser/foundation_probe.o build/browser/frame.o: user/browser/foundation.mk
