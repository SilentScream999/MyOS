include user/browser/ports.mk
XML_ROOT := third_party/libxml2
XML_NAMES := buf chvalid dict entities encoding error globals hash list parser parserInternals SAX2 threads tree uri valid xmlIO xmlmemory xmlstring HTMLparser HTMLtree
XML_OBJS := $(addprefix build/browser/xml/,$(addsuffix .o,$(XML_NAMES)))
# Linux headers supply C declarations only. Link no host runtime or startup files.
XML_FLAGS := -std=c11 -D_DEFAULT_SOURCE -I$(XML_ROOT) -I$(XML_ROOT)/include -I. -O2 -ffunction-sections -fdata-sections
build/browser/xml/%.o: $(XML_ROOT)/%.c user/browser/build.mk
	@mkdir -p $(@D)
	$(CC) $(XML_FLAGS) -ffreestanding -fno-stack-protector -fno-pie -mno-red-zone -include user/browser/xml_platform.h -MMD -MP -c $< -o $@
build/browser/%.o: user/browser/%.cpp build/tls/roots.h user/browser/build.mk .storage-test/user-config
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
build/browser.elf: build/browser/main.o build/browser/runtime.o build/tls/platform.o build/tls/runtime.o build/tls/libmbedtls.a $(PORT_RUNTIME) build/browser/libports.a
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
build/browser/xml/tokens.o: user/browser/tokens.c
	@mkdir -p $(@D)
	$(CC) $(XML_FLAGS) -ffreestanding -fno-stack-protector -fno-pie -mno-red-zone -include user/browser/xml_platform.h -MMD -MP -c $< -o $@
-include $(XML_OBJS:.o=.d) build/browser/xml/tokens.d build/browser/main.d build/browser/runtime.d
.PHONY: browser-image
browser-image:
	@mkdir -p .storage-test/browser
	$(MAKE) usb-image BROWSER_JS=jsc PERSIST_DISK=.storage-test/browser/wyzar-browser.img ROOT_MIB=128 FRESH=0

XML_HOST := $(addprefix .storage-test/browser/xml/,$(addsuffix .o,$(XML_NAMES)))
.storage-test/browser/xml/%.o: $(XML_ROOT)/%.c user/browser/build.mk
	@mkdir -p $(@D)
	$(CC) $(XML_FLAGS) -O1 -g -fsanitize=address,undefined -MMD -MP -c $< -o $@
-include $(XML_HOST:.o=.d)
.PHONY: test-browser
test-browser: $(XML_HOST) build/browser/wk/reader.o build/browser/libwebkit-reader.a
	@mkdir -p .storage-test/browser
	$(CC) $(XML_FLAGS) -O1 -g -fsanitize=address,undefined -c user/browser/tokens.c -o .storage-test/browser/tokens.o
	$(CXX) -std=c++20 -O1 -g -no-pie -Wl,--gc-sections -fsanitize=address,undefined -I. tests/browser_test.cpp .storage-test/browser/tokens.o $(XML_HOST) -o .storage-test/browser/reader
	.storage-test/browser/reader
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. -DTEST_WEBCORE -Wl,--gc-sections tests/browser_test.cpp build/browser/wk/reader.o build/browser/libwebkit-reader.a -o .storage-test/browser/test-webcore
	.storage-test/browser/test-webcore
include user/browser/probe.mk
include user/browser/engine.mk
include user/browser/foundation.mk

include user/browser/network.mk
include user/browser/display.mk
include user/browser/graphics.mk
include user/browser/webkit.mk
include user/browser/content.mk
