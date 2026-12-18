build/browser/probe.o: tests/browser_probe.c user/browser/probe.mk
build/browser/sockets.o: user/browser/sockets.c user/browser/probe.mk
build/browser/probe.o build/browser/sockets.o:
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -target x86_64-elf -nostdlibinc -Iuser/browser/freestanding -Iuser/tls/libc -c $< -o $@
PORT_CXX = $(PORT_FLAGS) -std=c++20 -femulated-tls -fno-exceptions -fno-rtti -D_GLIBCXX_GTHREAD_USE_WEAK=0 -include user/browser/cxx_config.h
build/browser/cxx-probe.o: tests/browser_cxx_probe.cpp user/browser/probe.mk
	@mkdir -p $(@D)
	$(CXX) $(PORT_CXX) -MMD -MP -c $< -o $@
build/browser/cxx.o: user/browser/cxx.cpp user/browser/probe.mk
	@mkdir -p $(@D)
	$(CXX) $(PORT_CXX) -MMD -MP -c $< -o $@
build/browser/libwyzar-cxx.a: build/browser/cxx.o
	$(AR) rcs $@ $^
build/browser/probe.elf: build/browser/probe.o build/browser/cxx-probe.o build/browser/libwyzar-cxx.a build/browser/runtime.o build/browser/sqlite_os.o $(PORT_RUNTIME) build/tls/platform.o build/tls/runtime.o build/tls/libmbedtls.a build/browser/libports.a
	$(LD) --gc-sections -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
build/browser/probe.elf build/browser.elf: build/browser/sockets.o
-include build/browser/probe.d build/browser/cxx-probe.d build/browser/cxx.d build/browser/sockets.d

.PHONY: test-private-vm test-browser-runtime
test-private-vm:
	@mkdir -p .storage-test/browser
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/private_vm_test.cpp -o .storage-test/browser/private-vm
	.storage-test/browser/private-vm
test-browser-runtime: all build/browser/probe.elf test-private-vm
	python3 tests/qemu_browser_runtime.py
