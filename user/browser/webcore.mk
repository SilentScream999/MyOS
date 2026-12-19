# Development-only targets. Keep upstream headers, generated sources and
# executables out of the reader build and the persistent USB image.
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

# The full link also needs the rest of the upstream compilation groups.
.PHONY: webkit-webcore-engine
webkit-webcore-engine: webkit-webcore-objects
	python3 tools/build_webcore_engine.py "$(WEBCORE_BUILD)" "$(WK_JOBS)"

# Strict offline test. Reuse the JSC worker and report the document test's
# status instead of running the IPC fixture. Never boot an incomplete link.
.PHONY: test-browser-webcore-document
test-browser-webcore-document: wyzar initrd.tar build/init.elf webkit-webcore-engine $(WEBCORE_PORT) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -Djsc_test_page=wyzar_render_document -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/document.o"
	$(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/document.o" $(WEBCORE_LINK) @"$(WEBCORE_BUILD)/engine.rsp" -o "$(WEBCORE_BUILD)/document.elf"
	strip -s -o "$(WEBCORE_BUILD)/document.stripped" "$(WEBCORE_BUILD)/document.elf"
	python3 tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --document

# Diagnostic only. This records unresolved entry points, never ships a trial ELF.
.PHONY: webkit-webcore-link-report
webkit-webcore-link-report: webkit-webcore-probe webkit-webcore-engine
	python3 tools/webcore_link_report.py "$(WEBCORE_BUILD)" $(WEBCORE_PARENT) @"$(WEBCORE_BUILD)/engine.rsp"
