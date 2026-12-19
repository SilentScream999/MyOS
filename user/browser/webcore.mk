# Development-only targets. Keep upstream headers, generated sources and
# executables out of the reader build and the persistent USB image.
WEBCORE_BUILD ?= $(abspath $(JSC_BUILD))-webcore
WEBCORE_ARCHIVES ?= .storage-test/browser/src
.PHONY: webkit-webcore-objects webkit-webcore-probe test-browser-webcore
build/browser/libxml.a: $(XML_OBJS)
	$(AR) rcs $@ $^

webkit-webcore-objects: build/browser/libxml.a build/browser/libgraphics.a build/browser/libports.a | check-webkit-sdk
	python3 tools/build_webcore.py "$(WEBCORE_ARCHIVES)" "$(WK_SDK)" "$(JSC_BUILD)" "$(WEBCORE_BUILD)" "$(RUBY)" "$(WK_JOBS)"

WEBCORE_CAIRO = build/browser/libcairo.a build/browser/scale.o
WEBCORE_LINK = @"$(WEBCORE_BUILD)/objects.rsp" $(WEBCORE_CAIRO) $(JSC_NATIVE_LIBS)
WEBCORE_PARENT = $(JSC_GUEST_LINK) --wrap=abort "$(WEBCORE_BUILD)/probe.o" $(WEBCORE_LINK)
webkit-webcore-probe: webkit-webcore-objects $(WEBCORE_CAIRO) $(JSC_PORT) $(JSC_LIBS) $(CONTENT_RUNTIME)
	$(CC) $(ENGINE_C) $(JSC_INCLUDES) -D__wyzar__ -c tests/browser_jsc_probe.c -o "$(WEBCORE_BUILD)/probe.o"
	$(CC) $(ENGINE_C) -D__wyzar__ -c tests/browser_webcore_child.c -o "$(WEBCORE_BUILD)/child.o"
	$(WEBCORE_PARENT) -o "$(WEBCORE_BUILD)/probe.elf"
	$(JSC_GUEST_LINK) "$(WEBCORE_BUILD)/child.o" $(WEBCORE_LINK) -o "$(WEBCORE_BUILD)/child.elf"
	strip -s -o "$(WEBCORE_BUILD)/probe.stripped" "$(WEBCORE_BUILD)/probe.elf"
	strip -s -o "$(WEBCORE_BUILD)/child.stripped" "$(WEBCORE_BUILD)/child.elf"

test-browser-webcore: wyzar initrd.tar build/init.elf webkit-webcore-probe
	python3 tests/qemu_browser_jsc.py "$(WEBCORE_BUILD)" --webcore

# Diagnostic only. This records unresolved entry points, never ships a trial ELF.
.PHONY: webkit-webcore-link-report
webkit-webcore-link-report: webkit-webcore-probe
	python3 tools/webcore_link_report.py "$(WEBCORE_BUILD)" $(WEBCORE_PARENT)
