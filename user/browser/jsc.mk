# Standalone compile check. The reader archive deliberately excludes this
# object because the full C-loop build supplies its own VM.
.PHONY: webkit-vm
webkit-vm: build/browser/jsc/VM.o
	@nm -C $< | grep -q ' T JSC::VM::'
	@echo "JavaScriptCore VM object compiled"

JSC_VM_DIRS := API assembler dfg domjit jit tools wasm
build/browser/jsc/VM.o: $(WK_ROOT)/JavaScriptCore/runtime/VM.cpp user/browser/jsc.mk user/browser/webkit.mk | check-webkit-sdk
	@mkdir -p $(@D)
	@$(WK_CXX) $(WK_FLAGS) $(addprefix -I$(WK_ROOT)/JavaScriptCore/,$(JSC_VM_DIRS)) -c $< -o $@

-include build/browser/jsc/VM.d

# Build the same adapter for the target as a compile check, and exercise
# the page engine with a real host VM in a separate, optional test.
JSC_INCLUDES := -I$(WK_ROOT)/Derived -I$(WK_ROOT)
WEBKIT_HOST_LIBS ?= -l:libjavascriptcoregtk-4.1.so.0
.PHONY: webkit-jsc-adapter test-browser-jsc test-browser-upstream
webkit-jsc-adapter: build/browser/script_jsc.o
build/browser/script_jsc.o: user/browser/script_jsc.c user/browser/jsc.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c $< -o $@
-include build/browser/script_jsc.d

test-browser-jsc: $(PAGE_IPC) build/browser/wk/reader.o build/browser/wk/style.o build/browser/libwebkit-reader.a
	@mkdir -p .storage-test/browser
	$(CC) -O1 -g -I. $(JSC_INCLUDES) -c user/browser/script_jsc.c -o .storage-test/browser/jsc.o
	$(CXX) -fuse-ld=lld -Wl,--exclude-libs,ALL -std=c++20 -no-pie -O1 -g -Wl,--gc-sections,--version-script=user/browser/jsc_host.map tests/browser_content.cpp user/browser/tree.cpp -I. .storage-test/browser/jsc.o $^ $(WEBKIT_HOST_LIBS) -o .storage-test/browser/jsc
	JSC_useJIT=false timeout 20s .storage-test/browser/jsc

test-browser-upstream:
	python3 tests/browser_upstream.py

# Full release sources are optional and stay outside the OS build.
RUBY ?= ruby
WK_JOBS ?= 4
.PHONY: webkit-runtime
webkit-runtime: WK_SDK := $(abspath $(WK_SDK))
webkit-runtime: webkit-jsc-adapter | check-webkit-sdk
	@LD_LIBRARY_PATH=$(WK_SDK)/lib/x86_64-linux-gnu$${LD_LIBRARY_PATH:+:$$LD_LIBRARY_PATH} python3 tools/build_webkit_runtime.py \
		"$(WK_SOURCE)" "$(RUBY)" "$(WK_JOBS)" $(WK_SDK)/bin/clang++-20 $(filter-out -MMD -MP,$(WK_FLAGS))

# Diagnostic partial link, independent of both packaged engine profiles. Run after
# webkit-runtime. Never package the experimental executable automatically.
.PHONY: webkit-jsc-link
webkit-jsc-link: $(PAGE_IPC) build/browser/content.o build/browser/tree.o build/browser/wk/style.o \
	build/browser/script_jsc.o build/browser/jsc/runtime.o build/browser/wk/reader.o \
	build/browser/libwebkit-reader.a $(CONTENT_RUNTIME)
	@$(LD) --gc-sections --error-limit=0 -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 \
		$^ -o build/browser/jsc/webcontent.elf 2>build/browser/jsc/link.log || { \
		head -12 build/browser/jsc/link.log; \
		echo "See build/browser/jsc/link.log for all diagnostics"; exit 1; }

# Source-built C-loop. Keep the upstream CMake tree on a Linux filesystem
# (especially under WSL). Both links use the same interpreter objects.
JSC_BUILD ?= $(abspath .storage-test/browser/jsc-source)
ICU_ARCHIVE ?= .storage-test/browser/src/icu77.tgz
JSC_LIBS = $(JSC_BUILD)/support.o $(addprefix $(JSC_BUILD)/build/lib/,libJavaScriptCore.a libWTF.a libbmalloc.a) $(JSC_BUILD)/libicu-jsc.a
# Never silently substitute QuickJS when the image requests JSC.
$(JSC_LIBS):
	@echo "Missing $@. Run make webkit-jsc-source first with the same JSC_BUILD. See docs/BROWSER.md." >&2
	@exit 1

JSC_READER = $(PAGE_IPC) build/browser/wk/reader.o build/browser/wk/style.o
JSC_HOST_FLAGS = -DTEST_SOURCE_JSC -std=c++20 -fuse-ld=lld -Wl,--exclude-libs,ALL,--gc-sections \
    -Wl,--export-dynamic-symbol=document_op,--export-dynamic-symbol=page_bindings -no-pie -O1 -g -I.
.PHONY: webkit-jsc-icu webkit-jsc-source test-browser-jsc-source webkit-jsc-source-link
webkit-jsc-icu: | check-webkit-sdk
	python3 tools/build_jsc_icu.py "$(ICU_ARCHIVE)" "$(WK_SDK)" "$(JSC_BUILD)" "$(WK_JOBS)"

webkit-jsc-source: webkit-jsc-icu | check-webkit-sdk
	python3 tools/build_jsc.py "$(WK_SOURCE)" "$(WK_SDK)" "$(JSC_BUILD)" "$(RUBY)" "$(WK_JOBS)"

# Keep WebKit's private WTF ABI inside the host library. Export only the
# scripting adapter to the reader. The host supplies POSIX services.
test-browser-jsc-source: $(JSC_READER) build/browser/libwebkit-reader.a
	$(CC) -fPIC -O2 -I. $(JSC_INCLUDES) -c user/browser/script_jsc.c -o $(JSC_BUILD)/script.o
	$(CXX) -shared -fuse-ld=lld -Wl,--gc-sections,--exclude-libs,ALL,-Bsymbolic-functions \
	    $(JSC_BUILD)/script.o $(JSC_LIBS) -lpthread -ldl -latomic -o $(JSC_BUILD)/adapter.so
	@readelf -d $(JSC_BUILD)/adapter.so >$(JSC_BUILD)/dynamic.txt
	@if grep -Ei 'NEEDED.*lib(icu|javascriptcore)' $(JSC_BUILD)/dynamic.txt; then \
	    echo "Unexpected dependency on host ICU or JavaScriptCore"; exit 1; fi
	@set -e; for test in browser_content browser_process; do \
	    $(CXX) $(JSC_HOST_FLAGS) tests/$$test.cpp user/browser/tree.cpp $^ $(abspath $(JSC_BUILD))/adapter.so -o $(JSC_BUILD)/$$test; \
	    timeout 30s $(JSC_BUILD)/$$test; \
	done

# The full archives provide their own Lexer, Yarr and WTF implementations.
JSC_WEB_OBJECTS = $(JSC_READER) build/browser/tree.o build/browser/script_jsc.o \
    $(filter-out build/browser/wk/WTF/% build/browser/wk/JavaScriptCore/%,$(WK_OBJ))
JSC_PORT = $(JSC_BUILD)/guest/port.o
JSC_NATIVE_LIBS = $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME) $(shell gcc -print-libgcc-file-name)
JSC_GUEST_LINK = $(LD) --wrap=getenv --gc-sections --error-limit=0 -nostdlib -z max-page-size=0x1000 -Ttext=0x400000

$(JSC_PORT): tools/build_jsc_guest.py third_party/webkit/WTF/wtf/text/AtomStringImpl.cpp user/browser/worker_stack.h $(JSC_BUILD)/support.o $(wildcard user/browser/jsc/* \
    third_party/jsc-abi/*.cc third_party/jsc-abi/*.h third_party/jsc-abi/*/*.cc third_party/musl/jsc/*.c) | check-webkit-sdk
	python3 tools/build_jsc_guest.py "$(JSC_BUILD)" "$(WK_SDK)"

build/browser/content-jsc.o: user/browser/content.cpp user/browser/jsc.mk
	@mkdir -p $(@D)
	$(CXX) $(PORT_CXX) -DBROWSER_JSC -MMD -MP -c $< -o $@
-include build/browser/content-jsc.d

.PHONY: webcontent-engine
# Keep ordinary builds possible on hosts that only have the small reader
# SDK. The dedicated browser image always requests the full interpreter.
BROWSER_JS ?= $(if $(wildcard $(JSC_BUILD)/support.o),jsc,quickjs)
ifeq ($(BROWSER_JS),jsc)
WEB_CHILD := build/browser/jsc/source-content.elf
else ifeq ($(BROWSER_JS),quickjs)
WEB_CHILD := build/browser/quickjs-content.elf
else
$(error BROWSER_JS must be jsc or quickjs)
endif
# Switching profiles must never package an older child from the other VM.
build/webcontent.elf: $(WEB_CHILD) webcontent-engine
	@cmp -s $< $@ || cp $< $@

webkit-jsc-source-link: build/browser/jsc/source-content.elf
build/browser/jsc/source-content.elf: $(JSC_WEB_OBJECTS) build/browser/content-jsc.o $(JSC_PORT) $(CONTENT_RUNTIME) $(JSC_LIBS) user/browser/jsc.mk
	@mkdir -p build/browser/jsc
	@$(JSC_GUEST_LINK) $(JSC_WEB_OBJECTS) build/browser/content-jsc.o $(JSC_NATIVE_LIBS) \
	    -o build/browser/jsc/source-content.elf 2>build/browser/jsc/source-link.log || { \
	    head -12 build/browser/jsc/source-link.log; exit 1; }

.PHONY: webkit-jsc-guest-probe test-browser-jsc-guest
webkit-jsc-guest-probe: $(JSC_WEB_OBJECTS) $(JSC_PORT) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c tests/browser_jsc_probe.c -o $(JSC_BUILD)/probe.o
	$(CXX) $(PORT_CXX) -c tests/browser_jsc_page.cpp -o $(JSC_BUILD)/page.o
	@$(JSC_GUEST_LINK) --wrap=abort $(JSC_BUILD)/probe.o $(JSC_BUILD)/page.o \
	    $(JSC_WEB_OBJECTS) $(JSC_NATIVE_LIBS) -o $(JSC_BUILD)/probe.elf
	strip -s -o $(JSC_BUILD)/probe.stripped $(JSC_BUILD)/probe.elf

test-browser-jsc-guest: wyzar initrd.tar build/init.elf webkit-jsc-guest-probe webkit-jsc-source-link
	python3 tests/qemu_browser_jsc.py "$(JSC_BUILD)"

# Run a small native IPC parent against the actual packaged webcontent.
.PHONY: test-browser-jsc-sandbox
test-browser-jsc-sandbox: wyzar initrd.tar build/init.elf $(PAGE_IPC) build/browser/libwebkit-reader.a $(CONTENT_RUNTIME)
	@test "$(BROWSER_JS)" = jsc
	$(CXX) $(PORT_CXX) -c tests/browser_jsc_sandbox.cpp -o $(JSC_BUILD)/sandbox.o
	@$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 \
	    $(JSC_BUILD)/sandbox.o $(PAGE_IPC) build/browser/libwebkit-reader.a $(CONTENT_RUNTIME) -o $(JSC_BUILD)/sandbox.elf
	python3 tests/qemu_browser_jsc.py "$(JSC_BUILD)" --sandbox
