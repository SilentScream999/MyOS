# Standard and diagnostic images use the same restricted WebKit page worker.
WEBCORE_BUILD ?= $(abspath $(JSC_BUILD))-webcore
WEBCORE_ARCHIVES ?= .storage-test/browser/src
.PHONY: test-browser-webcore-reference
test-browser-webcore-reference:
	python3 tests/browser_upstream.py --tideline

.PHONY: webkit-webcore-objects webkit-webcore-probe test-browser-webcore
WEBCORE_XML_OBJS = $(XML_OBJS:build/browser/xml/%.o=build/browser/webcore-xml/%.o)
build/browser/webcore-xml/%.o: $(XML_ROOT)/%.c user/browser/build.mk user/browser/webcore.mk
	@mkdir -p $(@D)
	$(CC) $(XML_FLAGS) -DLIBXML_PUSH_ENABLED=1 -ffreestanding -fno-stack-protector -fno-pie -mno-red-zone -include user/browser/xml_platform.h -MMD -MP -c $< -o $@
-include $(WEBCORE_XML_OBJS:.o=.d)
build/browser/libwebcore-xml.a: $(WEBCORE_XML_OBJS)
	$(AR) rcs $@ $^

webkit-webcore-objects: build/browser/libwebcore-xml.a build/browser/libgraphics.a build/browser/libports.a | check-webkit-sdk
	python3 tools/build_webcore.py "$(WEBCORE_ARCHIVES)" "$(WK_SDK)" "$(JSC_BUILD)" "$(WEBCORE_BUILD)" "$(RUBY)" "$(WK_JOBS)"

WEBCORE_FONT_FLAGS = $(ENGINE_C) $(GRAPHICS_INC) $(ENGINE_INC) -Ithird_party/cairo/src -DCAIRO_HAS_FT_FONT=1
build/browser/webcore-font.o: user/browser/webcore/font.c user/browser/webcore/WyzarFont.h
	@mkdir -p $(@D)
	$(CC) $(WEBCORE_FONT_FLAGS) -c $< -o $@
$(WEBCORE_BUILD)/cairo-ft-font.c: | webkit-webcore-objects
	@test -f "$@"
$(WEBCORE_BUILD)/cairo-ft-font.o: $(WEBCORE_BUILD)/cairo-ft-font.c user/browser/webcore.mk
	$(CC) $(WEBCORE_FONT_FLAGS) -DHAVE_CONFIG_H -c "$<" -o "$@"
-include build/browser/webcore-font.d $(WEBCORE_BUILD)/cairo-ft-font.d
WEBCORE_CAIRO = build/browser/webcore-font.o build/browser/selawik.o build/browser/ft/base/ftsynth.o \
    $(WEBCORE_BUILD)/cairo-ft-font.o build/browser/libcairo.a build/browser/scale.o
WEBCORE_PORT = $(WEBCORE_CAIRO) build/browser/sqlite_os.o build/browser/socket_ops.o
WEBCORE_LINK = @"$(WEBCORE_BUILD)/objects.rsp" "$(WEBCORE_BUILD)/build/lib/libPAL.a" $(WEBCORE_PORT) build/browser/libports.a build/browser/libwebcore-xml.a $(JSC_NATIVE_LIBS)
# Select the guest filesystem before the archive's host implementation.
WEBCORE_ENGINE_LINK = build/browser/webcore-transfer.o build/browser/webcore-window.o build/browser/network.o @"$(WEBCORE_BUILD)/engine.rsp" $(subst build/browser/runtime.o,build/browser/webcore-runtime.o,$(WEBCORE_LINK)) build/browser/libbrowser-av.a
build/browser/webcore-runtime.o: user/browser/runtime.cpp user/browser/webcore/DocumentHeap.h .storage-test/user-config
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -DWYZAR_WEBCORE_DOCUMENT -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -I. -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
build/browser/webcore-window.o: user/browser/main.cpp build/tls/roots.h .storage-test/user-config
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -DWYZAR_WEBCORE_DOCUMENT -ffunction-sections -fdata-sections -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -I. -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
-include build/browser/webcore-runtime.d build/browser/webcore-window.d
WEBCORE_PARENT = $(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/probe.o" $(WEBCORE_LINK)
webkit-webcore-probe: webkit-webcore-objects $(WEBCORE_PORT) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/probe.o"
	$(CC) $(ENGINE_C) -D__wyzar__ -c tests/browser_webcore_child.c -o "$(WEBCORE_BUILD)/child.o"
	$(WEBCORE_PARENT) -o "$(WEBCORE_BUILD)/probe.elf"
	$(JSC_GUEST_LINK) "$(WEBCORE_BUILD)/child.o" $(WEBCORE_LINK) -o "$(WEBCORE_BUILD)/child.elf"
	strip -s -o "$(WEBCORE_BUILD)/probe.stripped" "$(WEBCORE_BUILD)/probe.elf"
	strip -s -o "$(WEBCORE_BUILD)/child.stripped" "$(WEBCORE_BUILD)/child.elf"

test-browser-webcore: wyzar initrd.tar build/init.elf webkit-webcore-probe
	python3 tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --webcore

# Component preview uses a small, offline-only tree and box walker.
.PHONY: test-browser-webcore-preview
test-browser-webcore-preview: wyzar initrd.tar build/init.elf webkit-webcore-objects $(WEBCORE_PORT) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -Djsc_test_page=wyzar_preview -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/preview-probe.o"
	$(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/preview-probe.o" $(WEBCORE_LINK) -o "$(WEBCORE_BUILD)/preview.elf"
	strip -s -o "$(WEBCORE_BUILD)/preview.stripped" "$(WEBCORE_BUILD)/preview.elf"
	python3 tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --preview

# Reuse the pinned native codecs with bounded memory reads; no FFmpeg protocols.
BROWSER_AV_OBJECTS = build/browser/av-decode.o build/browser/av-platform.o build/browser/av-ffplatform.o
build/browser/av-decode.o: user/browser/webcore/MediaDecode.c user/browser/webcore/MediaDecode.h user/video/media.h
	@mkdir -p $(@D)
	$(CC) $(FFMPEG_FLAGS) -I. -MMD -MP -c $< -o $@
build/browser/av-platform.o: user/browser/webcore/MediaPlatform.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -I. -D__wyzar__ -MMD -MP -c $< -o $@
build/browser/av-ffplatform.o: user/video/ffplatform.c
	@mkdir -p $(@D)
	$(CC) $(FFMPEG_FLAGS) -Dlocaltime_r=wyzar_av_localtime_r -Dmktime=wyzar_av_mktime -MMD -MP -c $< -o $@
build/browser/libbrowser-av.a: $(BROWSER_AV_OBJECTS) build/video/media.o $(VIDEO_CODEC_OBJS) $(VIDEO_MATH_OBJS)
	$(AR) rcs $@ $^
-include $(BROWSER_AV_OBJECTS:.o=.d)

.PHONY: test-browser-media
test-browser-media: build/browser/libbrowser-av.a
	python3 tests/run_browser_media_tests.py

# The full link also needs the rest of the upstream compilation groups.
.PHONY: webkit-webcore-engine
webkit-webcore-engine: build/browser/libbrowser-av.a build/browser/webcore-transfer.o webkit-webcore-objects build/browser/network.o build/browser/webcore-runtime.o build/browser/webcore-window.o
	python3 tools/build_webcore_engine.py "$(WEBCORE_BUILD)" "$(WK_JOBS)"

# Strict offline test. Reuse the JSC worker and report the document test's
# status instead of running the IPC fixture. Never boot an incomplete link.
.PHONY: test-browser-webcore-document
test-browser-webcore-document: build/browser/webcore-fallback.o wyzar initrd.tar build/init.elf webkit-webcore-engine $(WEBCORE_PORT) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -DWYZAR_WEBCORE_DOCUMENT -Djsc_test_page=wyzar_render_document -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/document.o"
	$(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/document.o" build/browser/webcore-fallback.o $(WEBCORE_ENGINE_LINK) -o "$(WEBCORE_BUILD)/document.elf"
	strip -s -o "$(WEBCORE_BUILD)/document.stripped" "$(WEBCORE_BUILD)/document.elf"
	python3 tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --document

WEBPROCESS_PORT = build/browser/packet-pair.o build/browser/webcore-sockets.o $(SERVICE_OBJ) build/browser/secure.o build/browser/libnetwork.a
WEBPROCESS_WRAP = $(addprefix --wrap=,close fcntl getsockopt getsockname getpeername sendmsg recvmsg)

.PHONY: test-browser-webprocess
test-browser-webprocess: build/browser/media.o wyzar initrd.tar build/init.elf webkit-webcore-engine build/browser/webcore-fallback.o $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME) $(WEBPROCESS_PORT)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -DWYZAR_WEBPROCESS -Djsc_test_page=wyzar_process_probe -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/process.o"
	$(CC) $(filter-out -std=gnu11,$(ENGINE_C)) -std=c++20 -fno-exceptions -fno-rtti -c tests/browser_webprocess.cpp -o "$(WEBCORE_BUILD)/process-test.o"
	$(JSC_GUEST_LINK) --wrap=web_publish --wrap=web_transfer --wrap=abort "$(WEBCORE_BUILD)/process-test.o" build/browser/media.o "$(WEBCORE_BUILD)/process.o" $(WEBPROCESS_WRAP) $(WEBPROCESS_PORT) build/browser/webcore-fallback.o $(WEBCORE_ENGINE_LINK) -o "$(WEBCORE_BUILD)/process.elf"
	strip -s -o "$(WEBCORE_BUILD)/process.stripped" "$(WEBCORE_BUILD)/process.elf"
	python3 -u tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --process

# Diagnostic only. This records unresolved entry points, never ships a trial ELF.
.PHONY: webkit-webcore-link-report
# WebCore supplies its own stream I/O in the guest runtime.
build/browser/webcore-sockets.o: user/browser/sockets.c user/browser/webcore.mk
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -target x86_64-elf -nostdlibinc -Iuser/browser/freestanding -Iuser/tls/libc -DWYZAR_WEBCORE_RUNTIME -c $< -o $@
-include build/browser/webcore-sockets.d
build/browser/webcore-transfer.o: user/browser/webcore/transfer.c user/browser/ipc.h src/core/ipc_abi.h
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c $< -o $@
build/browser/packet-pair.o: user/browser/webcore/PacketPair.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -c $< -o $@
.PHONY: webkit-service-link-report
webkit-service-link-report: build/browser/webcore-transfer.o $(WEBPROCESS_PORT) webkit-webcore-probe webkit-webcore-engine
	@set -e; dir="$(WEBCORE_BUILD)/service-soup"; for unit in soup-misc soup-cookie soup-cookie-jar soup-date-utils soup-uri-utils CookiePolicy; do \
	    $(CC) $(ENGINE_C) $(FOUNDATION_INC) -DG_DISABLE_CHECKS -DG_DISABLE_ASSERT -DGETTEXT_PACKAGE='"libsoup"' \
	        -I"$(WEBCORE_BUILD)/soup/libsoup" -I"$(WEBCORE_BUILD)/soup" -c "$$dir/$$unit.c" -o "$$dir/$$unit.o"; \
	done
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -DG_DISABLE_CHECKS -DG_DISABLE_ASSERT -DGLIB_COMPILATION -c "$(WEBCORE_BUILD)/service-soup/gdate.c" -o "$(WEBCORE_BUILD)/service-soup/gdate.o"
	python3 tools/webcore_link_report.py "$(WEBCORE_BUILD)" --services $(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/probe.o" $(WEBPROCESS_WRAP) $(WEBPROCESS_PORT) $(WEBCORE_ENGINE_LINK)

webkit-webcore-link-report: build/browser/webcore-transfer.o $(WEBPROCESS_PORT) webkit-webcore-probe webkit-webcore-engine
	python3 tools/webcore_link_report.py "$(WEBCORE_BUILD)" $(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/probe.o" $(WEBPROCESS_WRAP) $(WEBPROCESS_PORT) $(WEBCORE_ENGINE_LINK)

.PHONY: test-browser-webcore-heap
test-browser-webcore-heap:
	@mkdir -p .storage-test/browser
	$(CXX) -std=c++20 -O1 -g -no-pie -I. -fsanitize=address,undefined tests/browser_webcore_heap.cpp -o .storage-test/browser/document-heap
	.storage-test/browser/document-heap

# Separate diagnostic kernel for exception logs and the isolated fault fixture.
.storage-test/browser/kernel-webcore.o: src/kernel.cpp src/core/exec.h .storage-test/kernel-config
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -DWYZAR_WEBCORE_ISO -MMD -MP -I. -c $< -o $@
-include .storage-test/browser/kernel-webcore.d
.storage-test/browser/wyzar-webcore: .storage-test/browser/kernel-webcore.o .storage-test/s3-wake.o $(filter-out src/kernel.o,$(OBJ)) $(EXT4_OBJ) linker.ld
	$(LD) $(LDFLAGS) -T linker.ld -o $@ $(filter %.o,$^)

# Reuse a staged worker across unrelated OS builds. Rebuild explicitly
# with webcore-page-worker after updating external SDK or JSC libraries.
build/browser/webcore-page.elf: $(filter-out user/browser/webcore/PageClient.h user/browser/webcore/Profile.h user/browser/webcore/PassivePolicy.h,$(wildcard user/browser/webcore/*)) user/browser/webcore.mk user/browser/runtime.cpp $(wildcard user/browser/jsc/*) tools/build_jsc_guest.py tools/build_webcore.py tools/build_webcore_engine.py tools/webcore_platform.py src/core/ipc_abi.h build/browser/libbrowser-av.a
	$(MAKE) webcore-page-worker

.PHONY: webcore-page-worker
build/browser/webcore-fallback.o: assets/fonts/webcore/DejaVuSans.ttf assets/fonts/webcore/DroidSansFallbackFull.ttf
	@mkdir -p $(@D)
	cd assets/fonts/webcore && $(LD) -r -b binary -m elf_x86_64 $(notdir $^) -o $(abspath $@)

webcore-page-worker: build/browser/libbrowser-av.a build/browser/webcore-transfer.o build/browser/webcore-fallback.o build/browser/media.o $(WEBPROCESS_PORT) webkit-webcore-engine $(WEBCORE_PORT) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c user/browser/webcore/worker.c -o "$(WEBCORE_BUILD)/worker.o"
	$(JSC_GUEST_LINK) --wrap=clock_gettime --wrap=_ZN7WebCore8Document6cookieEv --wrap=_ZN7WebCore8Document9setCookieERKN3WTF6StringE --wrap=abort --wrap=_ZN3JSC24handleResourceExhaustionEPKciS1_S1_NS_22ResourceExhaustionCodeES1_S1_ "$(WEBCORE_BUILD)/worker.o" build/browser/webcore-fallback.o build/browser/media.o $(WEBPROCESS_WRAP) $(WEBPROCESS_PORT) $(filter-out build/browser/webcore-window.o,$(WEBCORE_ENGINE_LINK)) -o "$(WEBCORE_BUILD)/page.elf"
	strip -s -o "$(WEBCORE_BUILD)/page.stripped" "$(WEBCORE_BUILD)/page.elf"
	cp "$(WEBCORE_BUILD)/page.stripped" build/browser/webcore-page.elf

.PHONY: test-browser-webcore-navigation test-browser-webcore-public
test-browser-webcore-navigation test-browser-webcore-public: wyzar initrd.tar build/init.elf build/browser.elf .storage-test/browser/wyzar-webcore
	python3 tests/qemu_browser_webcore.py "$(WEBCORE_BUILD)" $(if $(filter test-browser-webcore-public,$@),--public)
