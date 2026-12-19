# WPE WebKit 2.54.5. Keep C++23 and its header ABI behind a C boundary.
# The compiler is a build tool. No Linux libraries enter the guest.
WK_ROOT := third_party/webkit
WK_SDK ?= .storage-test/browser/toolchain/usr
WK_CXX = LD_LIBRARY_PATH=$(WK_SDK)/lib/x86_64-linux-gnu $(WK_SDK)/bin/clang++-20
WK_INCLUDES := WebCore/dom WebCore/platform Derived WTF bmalloc WebCore/html/parser WebCore/platform/text \
	WebCore/css/parser WebCore/platform/graphics WebKit/Shared JavaScriptCore/yarr \
	JavaScriptCore/parser JavaScriptCore/runtime JavaScriptCore/bytecode \
	JavaScriptCore/heap JavaScriptCore/interpreter JavaScriptCore/builtins Derived/JavaScriptCore
WK_FLAGS = $(filter-out -ffreestanding,$(PORT_FLAGS)) -std=c++23 -nostdinc++ \
	-isystem $(WK_SDK)/include/c++/14 -isystem $(WK_SDK)/include/x86_64-linux-gnu/c++/14 \
	-femulated-tls -fno-exceptions -fno-rtti -DNDEBUG -D_GLIBCXX_GTHREAD_USE_WEAK=0 \
	-D__wyzar__ -DWTF_USE_SYSTEM_MALLOC=1 -DUSE_SYSTEM_MALLOC=1 -DENABLE_JIT=0 \
	-DENABLE_WEBASSEMBLY=0 -DENABLE_C_LOOP=1 -DBUILDING_WTF -DWEBCORE_EXPORT= \
	-DSIMDUTF_IMPLEMENTATION_HASWELL=0 -DSIMDUTF_IMPLEMENTATION_ICELAKE=0 \
	-DSIMDUTF_IMPLEMENTATION_WESTMERE=0 -DU_STATIC_IMPLEMENTATION \
	-include user/browser/cxx_config.h -include $(WK_ROOT)/JavaScriptCore/runtime/JSExportMacros.h \
	-Ithird_party/icu/source/common -I$(WK_ROOT) $(addprefix -I$(WK_ROOT)/,$(WK_INCLUDES)) -MMD -MP
WK_DIRS := WebCore/layout/layouttree WebCore/dom WebCore/css/parser Derived WTF/wtf WTF/wtf/text WTF/wtf/unicode WebCore/html/parser \
	WebCore/platform/text WebCore/platform/graphics JavaScriptCore/yarr JavaScriptCore/parser WebKit/Shared
WK_SRC := $(foreach dir,$(WK_DIRS),$(wildcard $(WK_ROOT)/$(dir)/*.cpp))
WK_OBJ := $(patsubst $(WK_ROOT)/%.cpp,build/browser/wk/%.o,$(WK_SRC))
WK_ALL := $(WK_OBJ) build/browser/wk/reader.o build/browser/wk/probe.o

.PHONY: check-webkit-sdk webkit
check-webkit-sdk:
	@test -x $(WK_SDK)/bin/clang++-20 || { echo "Run python3 tools/setup_webkit.py to install the local WebKit build tools."; exit 1; }

# Generated CSS names initialize more than 1200 static strings.
build/browser/wk/Derived/CSSValueKeywords.o: WK_FLAGS += -fconstexpr-steps=10000000
$(WK_OBJ): build/browser/wk/%.o: $(WK_ROOT)/%.cpp
build/browser/wk/reader.o: user/browser/webcore.cpp
build/browser/wk/probe.o: tests/browser_webkit.cpp
$(WK_ALL): user/browser/webkit.mk user/browser/cxx_config.h | check-webkit-sdk
	@mkdir -p $(@D)
	@echo "WebKit C++23 $(firstword $(filter %.cpp,$^))"
	@$(WK_CXX) $(WK_FLAGS) -c $(firstword $(filter %.cpp,$^)) -o $@
build/browser/libwebkit-reader.a: $(WK_OBJ)
	$(AR) rcs $@ $^
webkit: build/browser/libwebkit-reader.a build/browser/wk/reader.o build/browser/wk/probe.o
build/browser.elf build/browser/probe.elf: build/browser/wk/reader.o build/browser/libwebkit-reader.a build/browser/libwyzar-cxx.a
build/browser/probe.elf: build/browser/wk/probe.o
-include $(WK_ALL:.o=.d)
