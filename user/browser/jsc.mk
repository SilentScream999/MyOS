# Standalone compile check. The reader archive deliberately excludes this
# object until JSC has a native heap, interpreter and runtime.
.PHONY: webkit-vm
webkit-vm: build/browser/jsc/VM.o
	@nm -C $< | grep -q ' T JSC::VM::'
	@echo "JavaScriptCore VM object compiled (link and execution pending)"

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

# Diagnostic final link, independent of the working QuickJS child. Run after
# webkit-runtime. Never package the experimental executable automatically.
.PHONY: webkit-jsc-link
webkit-jsc-link: $(PAGE_IPC) build/browser/content.o build/browser/tree.o build/browser/wk/style.o \
	build/browser/script_jsc.o build/browser/jsc/runtime.o build/browser/wk/reader.o \
	build/browser/libwebkit-reader.a $(CONTENT_RUNTIME)
	@$(LD) --gc-sections --error-limit=0 -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 \
		$^ -o build/browser/jsc/webcontent.elf 2>build/browser/jsc/link.log || { \
		head -12 build/browser/jsc/link.log; \
		echo "See build/browser/jsc/link.log for all diagnostics"; exit 1; }
