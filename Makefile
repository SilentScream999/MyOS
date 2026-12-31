CC=clang
CXX=clang++
LD=ld.lld
.DEFAULT_GOAL := all

# Optional workstation settings survive clean; command-line options still win.
-include config.local.mk

.PHONY: setup setup-check test-setup
setup:
	@sh ./setup.sh $(SETUP_FLAGS)

setup-check:
	@sh ./setup.sh --check

test-setup:
	python3 tests/setup_build_test.py

.PHONY: test-wifi
test-wifi:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_probe_test.cpp -o .storage-test/iwl8265-probe-test
	.storage-test/iwl8265-probe-test
	python3 tools/vendor_iwl8265.py
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/tpm_inventory_test.cpp -o .storage-test/tpm-inventory-test
	.storage-test/tpm-inventory-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. -Ithird_party/uacpi/include tests/tpm_resources_test.cpp -o .storage-test/tpm-resources-test
	.storage-test/tpm-resources-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/tpm_capability_test.cpp -o .storage-test/tpm-capability-test
	.storage-test/tpm-capability-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_firmware_test.cpp -o .storage-test/iwl8265-firmware-test
	.storage-test/iwl8265-firmware-test third_party/iwl8265/iwlwifi-8265-36.ucode
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_nvm_test.cpp -o .storage-test/iwl8265-nvm-test
	.storage-test/iwl8265-nvm-test third_party/iwl8265/iwlwifi-8265-36.ucode
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_runtime_test.cpp -o .storage-test/iwl8265-runtime-test
	.storage-test/iwl8265-runtime-test third_party/iwl8265/iwlwifi-8265-36.ucode
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/wifi_scan_test.cpp -o .storage-test/wifi-scan-test
	.storage-test/wifi-scan-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_scan_test.cpp -o .storage-test/iwl8265-scan-test
	.storage-test/iwl8265-scan-test third_party/iwl8265/iwlwifi-8265-36.ucode
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/wifi_networks_test.cpp -o .storage-test/wifi-networks-test
	.storage-test/wifi-networks-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/wifi_session_test.cpp -o .storage-test/wifi-session-test
	.storage-test/wifi-session-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/wifi_data_test.cpp -o .storage-test/wifi-data-test
	.storage-test/wifi-data-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/iwl8265_association_test.cpp -o .storage-test/iwl8265-association-test
	.storage-test/iwl8265-association-test third_party/iwl8265/iwlwifi-8265-36.ucode

.PHONY: test-boot-timing test-boot-timing-qemu
test-boot-timing:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/boot_timing_test.cpp -o .storage-test/boot-timing-test
	.storage-test/boot-timing-test

test-boot-timing-qemu: iso
	python3 tests/qemu_boot_timing_test.py

.PHONY: test-platform-security test-platform-security-qemu
test-platform-security:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/platform_security_test.cpp -o .storage-test/platform-security-test
	.storage-test/platform-security-test

test-platform-security-qemu: all
	python3 tests/qemu_platform_security_test.py

.PHONY: test-network
test-network:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/network_test.cpp -o .storage-test/network-test
	.storage-test/network-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/network_services_test.cpp -o .storage-test/network-services-test
	.storage-test/network-services-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/tcp_stream_test.cpp -o .storage-test/tcp-stream-test
	.storage-test/tcp-stream-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/socket_test.cpp -o .storage-test/socket-test
	.storage-test/socket-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/network_inventory_test.cpp -o .storage-test/network-inventory-test
	.storage-test/network-inventory-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/rtl8168_test.cpp -o .storage-test/rtl8168-test
	.storage-test/rtl8168-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/pci_msi_test.cpp -o .storage-test/pci-msi-test
	.storage-test/pci-msi-test

.PHONY: test-battery
test-battery:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/acpi_alloc_cache_test.cpp -o .storage-test/acpi-alloc-cache-test
	.storage-test/acpi-alloc-cache-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. -iquote src/core -iquote src/drivers tests/runtime_report_test.cpp -o .storage-test/runtime-report-test
	ASAN_OPTIONS=detect_leaks=0 .storage-test/runtime-report-test
	python3 tests/run_ec_irq_idle_test.py
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DPOWER_DIAGNOSTICS=0 -I. tests/power_diagnostics_test.cpp -o .storage-test/power-diagnostics-off-test
	.storage-test/power-diagnostics-off-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DPOWER_DIAGNOSTICS=1 -I. tests/power_diagnostics_test.cpp -o .storage-test/power-diagnostics-on-test
	.storage-test/power-diagnostics-on-test
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/battery_test.cpp -o .storage-test/battery-test
	.storage-test/battery-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/acpi_runtime_poll_test.cpp -o .storage-test/acpi-runtime-poll-test
	.storage-test/acpi-runtime-poll-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/acpi_s3_platform_test.cpp -o .storage-test/acpi-s3-platform-test
	.storage-test/acpi-s3-platform-test

LIMINE_BIN = limine/limine

# Optimization level for the KERNEL. Default is -O0.
# Try:  rm -f src/*.o wyzar && make wyzar OPT=-O2
OPT ?= -O0

CFLAGS = $(OPT) -g -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
         -mno-red-zone -mcmodel=kernel -target x86_64-elf \
         -fno-builtin -fno-builtin-memset -fno-builtin-memcpy -fno-builtin-memmove \
         -fno-unwind-tables -fno-asynchronous-unwind-tables \
         -I. -Isrc -Isrc/arch -Isrc/core -Isrc/drivers -Isrc/fs -Isrc/gui

# Probe supported Intel hardware and use validated composition/page flips by
# default. Unsupported devices and failed bring-up keep the CPU path. GPU=0
# disables acceleration; GPU=1 GPU_COMPOSE=0 runs the visible blitter diagnostics.
# RCS follows composition by default. Supported Gen9 hardware must pass
# offscreen readback before enabling it; GPU_RENDER=0 keeps blitter composition.
GPU ?= 1
GPU_COMPOSE ?= $(GPU)
GPU_PRESENT ?= $(GPU_COMPOSE)
GPU_RENDER ?= $(GPU_COMPOSE)
GPU_RCS_ALPHA ?= $(GPU_RENDER)
GPU_GLASS ?= $(GPU_RCS_ALPHA)
# CPU-blur builds may use measured streaming copies. GPU builds keep large
# translucent backdrops on the blitter unless explicitly overridden.
GPU_BACKDROP_STREAM ?= $(if $(filter 1,$(GPU_GLASS)),0,1)
# Dedicated compositor AP: halt between fence checks; 0 keeps 1-ms sleeps.
SMP_GPU_WAIT_US ?= 250

# Enable the measured compositor optimizations with their parent paths.
GPU_OPAQUE_RETAIN ?= $(GPU_RCS_ALPHA)
GPU_ALPHA_MERGE ?= $(GPU_RENDER)
GPU_ALPHA_REPAIR_BATCH ?= $(GPU_RCS_ALPHA)
GPU_RETAINED_MENU ?= $(GPU_RCS_ALPHA)
GPU_EXACT_REPAIRS ?= $(GPU_RCS_ALPHA)
GPU_CURSOR_SAVE ?= $(GPU_PRESENT)
GPU_HW_CURSOR ?= $(GPU)
GPU_WIDE_BLITS ?= $(GPU_COMPOSE)

# Extended hardware stress sweeps and on-screen tracing. Normal RCS startup
# retains the short texture/scaling/alpha readback checks.
GPU_TRACE ?= 0
GPU_WORKLOAD ?= 0
GPU_FRAME_DIAGNOSTICS ?= 0
# A faster streaming copy raised CPU use without improving the alpha test's
# frame cadence on hardware. Keep automatic selection opt-in for comparisons.
GPU_SCANOUT_COPY_AUTO ?= 0
ifeq ($(GPU_RENDER),1)
ifneq ($(GPU_COMPOSE),1)
$(error GPU_RENDER=1 requires GPU_COMPOSE=1)
endif
ifneq ($(GPU),1)
$(error GPU_RENDER=1 requires GPU=1)
endif
endif
ifeq ($(GPU_PRESENT),1)
ifneq ($(GPU_COMPOSE),1)
$(error GPU_PRESENT=1 requires GPU_COMPOSE=1)
endif
ifneq ($(GPU),1)
$(error GPU_PRESENT=1 requires GPU=1)
endif
endif

# Taskbar clock (src/arch/rtc.h). Windows keeps LOCAL time in the hardware clock, so 0 matches the Windows clock on
# Windows-installed test machines. If the clock is off by whole hours, set minutes to ADD to the RTC value,
# e.g. UTC-7:  make clean && make iso CLOCK_UTC_OFFSET_MIN=-420
CLOCK_UTC_OFFSET_MIN ?= 0
# Raw RTC -> UTC correction for persistent filesystem timestamps. UTC RTC: 0;
# hardware clock set to UTC-7 local time: +420. Does not change the tray clock.
RTC_UTC_OFFSET_MIN ?= 0
# 1 = show seconds in the tray (handy to see at a glance that the clock is ticking).
CLOCK_SHOW_SECONDS ?= 0
# Extra boot performance counters are opt-in; normal logs retain errors/status.
BOOT_DIAGNOSTICS ?= 0
# Verbose sleep, EC, ThinkPad hotkey and wake snapshots; errors remain enabled.
POWER_DIAGNOSTICS ?= 0
# AP startup and a pinned compositor; application scheduling stays on the BSP.
# SMP=0 omits Limine's MP request for firmware troubleshooting.
SMP ?= 1
SMP_COMPOSITOR ?= 1
SMP_SELF_TEST ?= 0

CXXFLAGS = $(CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -mno-red-zone -DGPU_BRINGUP=$(GPU) \
           -DSMP_ENABLED=$(SMP) -DSMP_SELF_TEST=$(SMP_SELF_TEST) -DSMP_COMPOSITOR=$(SMP_COMPOSITOR) \
           -DGPU_COMPOSE=$(GPU_COMPOSE) \
           -DGPU_PRESENT=$(GPU_PRESENT) \
           -DGPU_RENDER=$(GPU_RENDER) \
           -DGPU_TRACE=$(GPU_TRACE) \
           -DGPU_RCS_ALPHA=$(GPU_RCS_ALPHA) \
           -DGPU_GLASS=$(GPU_GLASS) \
           -DGPU_BACKDROP_STREAM=$(GPU_BACKDROP_STREAM) \
           -DGPU_WORKLOAD=$(GPU_WORKLOAD) \
           -DGPU_OPAQUE_RETAIN=$(GPU_OPAQUE_RETAIN) \
           -DGPU_ALPHA_MERGE=$(GPU_ALPHA_MERGE) \
           -DGPU_ALPHA_REPAIR_BATCH=$(GPU_ALPHA_REPAIR_BATCH) \
           -DGPU_RETAINED_MENU=$(GPU_RETAINED_MENU) \
           -DGPU_HW_CURSOR=$(GPU_HW_CURSOR) \
           -DGPU_CURSOR_SAVE=$(GPU_CURSOR_SAVE) \
           -DGPU_WIDE_BLITS=$(GPU_WIDE_BLITS) \
           -DGPU_EXACT_REPAIRS=$(GPU_EXACT_REPAIRS) \
           -DGPU_FRAME_DIAGNOSTICS=$(GPU_FRAME_DIAGNOSTICS) \
           -DSMP_GPU_WAIT_US=$(SMP_GPU_WAIT_US) \
           -DGPU_SCANOUT_COPY_AUTO=$(GPU_SCANOUT_COPY_AUTO) \
           -DCLOCK_UTC_OFFSET_MIN=$(CLOCK_UTC_OFFSET_MIN) -DCLOCK_SHOW_SECONDS=$(CLOCK_SHOW_SECONDS) -DRTC_UTC_OFFSET_MIN=$(RTC_UTC_OFFSET_MIN) \
           -DBOOT_DIAGNOSTICS=$(BOOT_DIAGNOSTICS) -DPOWER_DIAGNOSTICS=$(POWER_DIAGNOSTICS)

LDFLAGS=-nostdlib -z max-page-size=0x1000

SRC=src/kernel.cpp
OBJ=$(SRC:.cpp=.o) src/gui/image.o src/gui/overlay_renderer.o src/gui/window_shadow.o src/gui/title_bar.o src/gui/window_glass.o src/gui/alpha_renderer.o src/gui/gpu_opaque_coverage.o
UACPI_SRC = $(wildcard third_party/uacpi/source/*.c)
UACPI_OBJ = $(UACPI_SRC:.c=.o)
OBJ += $(UACPI_OBJ) src/drivers/acpi_lock.o build/iwl8265-firmware.o build/wifi-service-image.o
VAULT_OBJ = build/vault/chacha20.o build/vault/poly1305.o build/vault/chachapoly.o build/vault/box.o build/vault/sha256.o
OBJ += $(VAULT_OBJ)

IWL8265_ASSETS := third_party/iwl8265/iwlwifi-8265-36.ucode third_party/iwl8265/LICENCE.iwlwifi_firmware third_party/iwl8265/UPSTREAM.json third_party/iwl8265/DRIVER-NOTICES.txt
.storage-test/iwl8265-firmware.ok: $(IWL8265_ASSETS) tools/vendor_iwl8265.py
	@mkdir -p .storage-test
	python3 tools/vendor_iwl8265.py
	@touch $@

build/iwl8265-firmware.o: src/drivers/iwl8265_firmware.S .storage-test/iwl8265-firmware.ok | build
	$(CC) -target x86_64-elf -c $< -o $@
CFLAGS += -Ithird_party/uacpi/include -DUACPI_USE_BUILTIN_STRING

src/drivers/acpi_lock.o: src/drivers/acpi_lock.c
	$(CC) $(CFLAGS) -std=c11 -O2 -MMD -MP -c $< -o $@

third_party/uacpi/source/%.o: third_party/uacpi/source/%.c
	$(CC) $(CFLAGS) -std=c11 -O2 -MMD -MP -c $< -o $@
include src/fs/ext4_config_flags.mk
EXT4_OBJ = $(EXT4_SRC:.c=.o) src/fs/ext4_libc.o third_party/fatfs/ff.o third_party/fatfs/ffunicode.o
CXXFLAGS += $(EXT4_CONFIG) $(EXT4_INC) -Isrc/fs/ext4_libc
$(OBJ) $(EXT4_OBJ): src/fs/ext4_config_flags.mk Makefile

# Make does not otherwise notice command-line flag changes. Preserve the stamp
# timestamp for identical builds, and rebuild kernel objects when flags change.
.PHONY: FORCE_KERNEL_CONFIG
FORCE_KERNEL_CONFIG:

.storage-test/kernel-config: FORCE_KERNEL_CONFIG
	@mkdir -p .storage-test
	@printf '%s\n' '$(CC) $(CXX) $(CFLAGS) $(CXXFLAGS)' > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@

$(OBJ) $(EXT4_OBJ): .storage-test/kernel-config

.PHONY: test-gpu-render test-gpu-perf test-gpu-alpha-wait
test-gpu-alpha-wait:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/gpu_alpha_tail_wait_test.cpp -o .storage-test/gpu-alpha-wait-test
	.storage-test/gpu-alpha-wait-test

test-gpu-perf: test-gpu-alpha-wait
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DGPU_FRAME_DIAGNOSTICS=1 -DGPU_RCS_ALPHA=1 -I. tests/gpu_perf_test.cpp -o .storage-test/gpu-perf-test
	.storage-test/gpu-perf-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DSTORAGE_HOST_TEST=1 -I. -iquote src/core -iquote src/drivers tests/live_log_test.cpp -o .storage-test/live-log-test
	.storage-test/live-log-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DSTORAGE_HOST_TEST=1 -DGPU_FRAME_DIAGNOSTICS=1 -I. -iquote src/core -iquote src/drivers tests/live_log_test.cpp -o .storage-test/live-log-test-large
	.storage-test/live-log-test-large
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DSTORAGE_HOST_TEST=1 -DWYZAR_S3_RUNTIME=1 -I. -iquote src/core -iquote src/drivers tests/live_log_test.cpp -o .storage-test/live-log-test-s3
	.storage-test/live-log-test-s3
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DGPU_WORKLOAD=1 -I. -Isrc/gui tests/gpu_workload_test.cpp -o .storage-test/gpu-workload-test
	.storage-test/gpu-workload-test

test-gpu-render:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/gpu_render_test.cpp -o .storage-test/gpu-render-test
	.storage-test/gpu-render-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/gpu_video_present_test.cpp -o .storage-test/gpu-video-present-test
	.storage-test/gpu-video-present-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gpu_pci_power_trace_test.cpp -o .storage-test/gpu-pci-power-test
	.storage-test/gpu-pci-power-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/nvidia_pci_test.cpp -o .storage-test/nvidia-pci-test
	.storage-test/nvidia-pci-test

# Generated app executables live under build/. Legacy make targets remain aliases.
APP_ELFS := $(addprefix build/,archive_manager.elf browser.elf bundle_demo.elf console.elf counter.elf \
             doom.elf explorer.elf extract.elf file_search.elf fn_diag.elf fn_special_diag.elf \
             glass_test.elf gpu_test.elf https.elf image_viewer.elf init.elf mp3_player.elf music_player.elf \
             notepad.elf quill.elf ledger.elf power_diag.elf screenshot.elf settings.elf task_manager.elf \
             video_player.elf wifi_check.elf win_test.elf)
$(APP_ELFS): | build
build:
	@mkdir -p $@

$(notdir $(APP_ELFS)): %.elf: build/%.elf
	@:
.PHONY: $(notdir $(APP_ELFS))

all: wyzar build/init.elf build/counter.elf build/win_test.elf build/gpu_test.elf initrd.tar build/wyzarboot.efi build/profiles.efi

initrd.tar: $(IWL8265_ASSETS) build/browser/webcore-page.elf

# Backward compatibility alias
myos: wyzar

wyzar: $(OBJ) $(EXT4_OBJ) .storage-test/s3-wake.o linker.ld
	$(LD) $(LDFLAGS) -T linker.ld -o $@ $(filter %.o,$^)

# Destructive wake checkpoints are selected only by the separate probe kernel.
.storage-test/kernel-s3-probe.o: src/kernel.cpp .storage-test/kernel-config
	$(CXX) $(CXXFLAGS) -DACPI_S3_PROBE=1 -MMD -MP -I. -c $< -o $@

.storage-test/s3-wake.o: src/arch/s3_wake.S
	@mkdir -p .storage-test
	$(CC) -target x86_64-elf -c $< -o $@

.storage-test/wyzar-s3-probe: .storage-test/kernel-s3-probe.o .storage-test/s3-wake.o $(filter-out src/kernel.o,$(OBJ)) $(EXT4_OBJ) linker.ld
	$(LD) $(LDFLAGS) -T linker.ld -o $@ $(filter %.o,$^)

-include .storage-test/kernel-s3-probe.d

$(EXT4_OBJ): %.o: %.c
	$(CC) -Isrc/fs/ext4_libc $(CFLAGS) -std=gnu11 $(EXT4_CONFIG) $(EXT4_INC) -MMD -MP -c $< -o $@

# The decoder uses the freestanding libc shim and the kernel heap. Optimize the
# per-pixel codec paths even when the rest of the kernel is a debug build.
src/gui/image.o: src/gui/image.cpp src/gui/image.h third_party/stb/stb_image.h
	$(CXX) -Isrc/fs/ext4_libc $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

# Keep the per-span overlay compositor optimized independently of kernel OPT.
src/gui/overlay_renderer.o: src/gui/overlay_renderer.cpp src/gui/overlay_renderer.h src/gui/window_overlay.h src/gui/drag_badge.h src/gui/ui_font.h src/gui/ui_font_data.h src/core/string.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

# Cached shadow strips are pixel work; keep them optimized like cursor overlays.
src/gui/window_shadow.o: src/gui/window_shadow.cpp src/gui/window_shadow.h src/gui/window_alpha.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

src/gui/window_glass.o: src/gui/window_glass.cpp src/gui/window_glass.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

src/gui/title_bar.o: src/gui/title_bar.cpp src/gui/title_bar.h src/gui/window_decorations.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

src/gui/alpha_renderer.o: src/gui/alpha_renderer.cpp src/gui/alpha_renderer.h src/gui/window_alpha.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

src/gui/gpu_opaque_coverage.o: src/gui/gpu_opaque_coverage.cpp src/gui/gpu_opaque_coverage.h src/gui/visibility.h
	$(CXX) $(CXXFLAGS) -O2 -MMD -MP -c $< -o $@

.PHONY: test-cpu-mailbox test-kernel-gate
test-kernel-gate:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. tests/kernel_gate_test.cpp -o .storage-test/kernel-gate-test
	.storage-test/kernel-gate-test

test-cpu-mailbox:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. tests/cpu_mailbox_test.cpp src/gui/alpha_renderer.cpp -o .storage-test/cpu-mailbox-test
	.storage-test/cpu-mailbox-test

.PHONY: test-alpha-renderer
test-alpha-renderer:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O2 -g -no-pie -fsanitize=address,undefined -I. tests/alpha_renderer_test.cpp src/gui/alpha_renderer.cpp -o .storage-test/alpha-renderer-test
	.storage-test/alpha-renderer-test

.PHONY: test-heap-regions
test-heap-regions:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. -iquote src/core -iquote src/arch tests/heap_regions_test.cpp -o .storage-test/heap-regions-test
	.storage-test/heap-regions-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. -iquote src/core -iquote src/arch tests/boot_heap_reclaim_test.cpp -o .storage-test/boot-heap-reclaim-test
	.storage-test/boot-heap-reclaim-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/user_arena_test.cpp -o .storage-test/user-arena-test
	.storage-test/user-arena-test

.PHONY: test-title-bar test-physical-pages
test-physical-pages:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. -iquote src/core -iquote src/arch tests/physical_pages_test.cpp -o .storage-test/physical-pages-test
	.storage-test/physical-pages-test

test-title-bar:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/title_bar_test.cpp src/gui/title_bar.cpp -o .storage-test/title-bar-test
	.storage-test/title-bar-test

.PHONY: test-damage-regions
test-damage-regions:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/damage_regions_test.cpp -o .storage-test/damage-regions-test
	.storage-test/damage-regions-test

.PHONY: test-scheduler-deadline
test-scheduler-deadline:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/scheduler_deadline_test.cpp -o .storage-test/scheduler-deadline-test
	.storage-test/scheduler-deadline-test

.PHONY: test-window-shadow
test-window-shadow:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/window_shadow_test.cpp src/gui/window_shadow.cpp -o .storage-test/window-shadow-test
	.storage-test/window-shadow-test

-include $(EXT4_OBJ:.o=.d)

.storage-test/ext4-image-tool: tools/ext4_image_tool.c $(EXT4_SRC) $(wildcard third_party/lwext4/include/*.h) src/fs/ext4_config_flags.mk
	mkdir -p .storage-test
	$(CC) -O2 -std=gnu11 $(EXT4_CONFIG) $(EXT4_INC) tools/ext4_image_tool.c $(EXT4_SRC) -o $@

.storage-test/ext4-host/%.o: third_party/lwext4/src/%.c src/fs/ext4_config_flags.mk
	mkdir -p .storage-test/ext4-host
	$(CC) -O1 -g -fsanitize=address,undefined $(EXT4_CONFIG) $(EXT4_INC) -c $< -o $@

.storage-test/ext4-test: tests/ext4_test.cpp tests/file_timestamp_checks.h src/fs/ext4_vfs.h src/fs/vfs.h src/drivers/block.h Makefile $(patsubst third_party/lwext4/src/%.c,.storage-test/ext4-host/%.o,$(EXT4_SRC))
	$(CXX) -O1 -g -std=c++20 -no-pie -fsanitize=address,undefined $(EXT4_CONFIG) $(EXT4_INC) -Isrc/fs -Isrc/drivers $< $(filter %.o,$^) -o $@

.storage-test/fatfs-host/%.o: third_party/fatfs/%.c third_party/fatfs/ff.h third_party/fatfs/ffconf.h Makefile
	mkdir -p .storage-test/fatfs-host
	$(CC) -O1 -g -fsanitize=address,undefined -DFF_USE_MKFS=1 -c $< -o $@

.storage-test/fat32-test: tests/fat32_test.cpp src/fs/fat32_vfs.h src/fs/fat_time.h src/fs/vfs.h src/drivers/block.h .storage-test/fatfs-host/ff.o .storage-test/fatfs-host/ffunicode.o
	$(CXX) -O1 -g -std=c++20 -no-pie -fsanitize=address,undefined -I. -Isrc/fs -Isrc/drivers $< $(filter %.o,$^) -o $@

.PHONY: test-fat32
test-fat32: .storage-test/fat32-test
	./.storage-test/fat32-test

.PHONY: test-exfat
test-exfat: .storage-test/fat32-test
	./.storage-test/fat32-test exfat

.storage-test/format-fat-fixture: tests/format_fat_fixture.cpp .storage-test/fatfs-host/ff.o .storage-test/fatfs-host/ffunicode.o
	$(CXX) -O1 -g -std=c++20 -no-pie -fsanitize=address,undefined -I. $^ -o $@

.PHONY: test-syscall-stack
test-syscall-stack:
	python3 tests/check_syscall_stack.py

.storage-test/ext4-test .storage-test/fat32-test: src/fs/file_operations.h src/fs/fileinfo.h
.storage-test/ext4-test .storage-test/autogrow-test .storage-test/journal-reformat-test: src/fs/file_time.h src/arch/rtc.h

test-explorer-safety: test-explorer test-fat32 test-exfat
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -iquote src/core -iquote src/drivers tests/ramfs_save_test.cpp -o .storage-test/ramfs-guard-test
	ASAN_OPTIONS=detect_leaks=0 .storage-test/ramfs-guard-test

test-explorer-safety-qemu:
	$(MAKE) iso PERSIST_DISK=.storage-test/explorer-hardening-seed.img ROOT_MIB=192
	python3 tests/qemu_explorer_safety_test.py
.PHONY: test-explorer-safety test-explorer-safety-qemu

.storage-test/autogrow-test: tests/autogrow_test.cpp src/fs/usb_autogrow.h src/fs/storage_policy.h src/fs/ext4_vfs.h src/fs/vfs.h src/drivers/block.h Makefile $(patsubst third_party/lwext4/src/%.c,.storage-test/ext4-host/%.o,$(EXT4_SRC))
	$(CXX) -O1 -g -std=c++20 -no-pie -fsanitize=address,undefined $(EXT4_CONFIG) $(EXT4_INC) -Isrc/fs -Isrc/drivers $< $(filter %.o,$^) -o $@

.storage-test/journal-reformat-test: tests/journal_reformat_test.cpp src/fs/ext4_vfs.h Makefile $(patsubst third_party/lwext4/src/%.c,.storage-test/ext4-host/%.o,$(EXT4_SRC))
	$(CXX) -O1 -g -std=c++20 -no-pie -fsanitize=address,undefined $(EXT4_CONFIG) $(EXT4_INC) -Isrc/fs -Isrc/drivers $< $(filter %.o,$^) -o $@

# Track header dependencies (wm.h, intel_gpu.h, ...) so editing a header rebuilds the kernel.
-include $(OBJ:.o=.d)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -I. -c $< -o $@

# Native apps draw their own contents; debug-only code generation makes their
# first frame visibly lag window creation. Keep kernel OPT independent.
USER_OPT ?= -O2
USER_CFLAGS = $(USER_OPT) -g -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
              -mno-red-zone -target x86_64-elf -fno-builtin \
              -fno-unwind-tables -fno-asynchronous-unwind-tables

# Flag changes must rebuild apps too, rather than leave stale debug binaries
include user/doom/doom.mk
include user/video/video.mk
include user/tls/build.mk
include user/browser/build.mk
include user/browser/jsc.mk
include user/browser/webcore.mk
include user/wifi/build.mk
build/wifi/service.o: user/wifi_service.cpp user/wifi_client.h user/wifi/build.mk .storage-test/user-config
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -MMD -MP -c $< -o $@
-include build/wifi/service.d
build/wifi-service.elf: build/wifi/service.o build/wifi/platform.o build/tls/runtime.o build/wifi/libcrypto.a
	$(LD) -nostdlib -s -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
build/wifi-service-image.o: src/drivers/wifi_service.S build/wifi-service.elf
	$(CC) -target x86_64-elf -c $< -o $@

user/console.o user/explorer.o user/notepad.o user/settings.o user/screenshot.o \
user/image_viewer.o user/music_player.o user/file_search.o user/archive_manager.o \
user/extract.o build/doom/platform.o build/video/player.o: src/gui/caret_blink.h

# packaged in a freshly built ISO. Keep the stamp stable for identical flags.
.PHONY: FORCE_USER_CONFIG
FORCE_USER_CONFIG:

.storage-test/user-config: FORCE_USER_CONFIG
	@mkdir -p .storage-test
	@printf '%s\n' '$(CC) $(CXX) $(USER_CFLAGS)' > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@

$(addprefix user/,init.o counter.o win_test.o gpu_test.o glass_test.o mp3_player.o music_player.o fn_diag.o bundle_demo.o explorer.o settings.o notepad.o task_manager.o image_viewer.o image_codec.o console.o file_search.o archive_manager.o archive_inflate.o): .storage-test/user-config

user/init.o: user/init.c user/shell_line.h user/wiz_cmd.h user/network_shell.h src/core/network_abi.h src/core/wiz.h src/core/app.h src/fs/fileinfo.h
	$(CC) $(USER_CFLAGS) -I. -c $< -o $@

user/mp3_player.o: user/mp3_player.cpp user/audio_resampler.h user/audio_sinc_table.h third_party/minimp3/minimp3.h user/codec_libc/string.h user/codec_libc/stdlib.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -Iuser/codec_libc -c $< -o $@

build/mp3_player.elf: user/mp3_player.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/music_player.o: user/music_player.cpp user/native_ui.h user/native_audio.h user/native_file_dialog.h user/native_text.h user/native_controls.h user/audio_resampler.h user/audio_sinc_table.h src/gui/power_icons.h src/fs/fileinfo.h src/gui/ui_font.h src/gui/ui_font_data.h third_party/minimp3/minimp3.h user/codec_libc/string.h user/codec_libc/stdlib.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -Iuser/codec_libc -c $< -o $@

build/music_player.elf: user/music_player.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

test-music-player:
	python3 tests/run_music_player_tests.py
.PHONY: test-music-player

user/fn_diag.o: user/fn_diag.cpp src/drivers/fn_trace.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/fn_diag.elf: user/fn_diag.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/fn_special_diag.o: user/fn_diag.cpp src/drivers/fn_trace.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -DFN_SPECIAL_CAPTURE=1 -I. -c $< -o $@

build/fn_special_diag.elf: user/fn_special_diag.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/power_diag.o: user/power_diag.cpp src/drivers/power_diag.h .storage-test/user-config
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/power_diag.elf: user/power_diag.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

build/init.elf: user/init.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

# A .wiz is a static ELF plus an appended package (manifest, icons, data); see
# docs/APP_PACKAGES.md. `make build/packages/NAME.wiz` packs build/NAME.elf using assets/apps/NAME/
# (app.manifest, optional data/) and the icon named by the manifest from the
# icon theme. Without assets/apps/NAME/app.manifest it is a plain copy, which is
# still a valid (unpackaged) .wiz. Keep build/NAME.elf available too.
WIZ_ASSETS = tools/wiz_pack.py $(wildcard assets/apps/*/app.manifest) $(wildcard assets/apps/*/data/*) \
             $(wildcard assets/icons/hicolor/*/apps/*.png)
PACKAGE_DIR := build/packages
# Shared with the persistent ext4 installer; adding a bundled app must update
# recovery and disk installations together.
BUNDLED_APPS := $(shell cat assets/apps/bundled.txt)
HELPER_APPS := $(shell cat assets/apps/helpers.txt)
HELPER_PACKAGES := $(addprefix $(PACKAGE_DIR)/,$(addsuffix .wiz,$(HELPER_APPS)))
BUNDLED_PACKAGES := $(addprefix $(PACKAGE_DIR)/,$(addsuffix .wiz,$(BUNDLED_APPS)))
PACKAGES := $(addprefix $(PACKAGE_DIR)/,counter.wiz win_test.wiz bundle_demo.wiz) $(BUNDLED_PACKAGES)
$(PACKAGE_DIR)/%.wiz: build/%.elf $(WIZ_ASSETS)
	mkdir -p $(@D)
	$(if $(wildcard assets/apps/$*/app.manifest),python3 tools/wiz_pack.py pack --elf $< --manifest assets/apps/$*/app.manifest --icons assets/icons/hicolor $(if $(wildcard assets/apps/$*/data),--data assets/apps/$*/data,) -o $@,cp $< $@)

packages: $(PACKAGES) $(HELPER_PACKAGES)
# Keep the existing sample shortcuts without creating files at the repo root.
$(notdir $(PACKAGES) $(HELPER_PACKAGES)): %.wiz: $(PACKAGE_DIR)/%.wiz
	@:
.PHONY: packages $(notdir $(PACKAGES) $(HELPER_PACKAGES))

# Host tests for the .wiz format, desktop integration, shell command and app library.
test-wiz:
	python3 tests/run_wiz_tests.py
.PHONY: test-wiz

test-explorer:
	python3 tests/run_explorer_tests.py
.PHONY: test-explorer

.PHONY: test-office test-office-interop
test-office-interop: test-office
	python3 tests/office_interop.py fixtures
	.storage-test/quill-test external
	.storage-test/ledger-test external
	python3 tests/office_interop.py verify

test-office:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/office_test.cpp user/archive_inflate.cpp -o .storage-test/ledger-test
	.storage-test/ledger-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -DWYZAR_QUILL -I. tests/office_test.cpp user/archive_inflate.cpp -o .storage-test/quill-test
	.storage-test/quill-test

test-notepad:
	python3 tests/run_notepad_tests.py
.PHONY: test-notepad

test-task-manager:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/task_manager_test.cpp -o .storage-test/task-manager-test
	.storage-test/task-manager-test .storage-test/task-manager.ppm
.PHONY: test-task-manager

.PHONY: test-cpu-snapshot
test-cpu-snapshot:
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -pthread -no-pie -fsanitize=address,undefined -I. tests/cpu_snapshot_test.cpp -o .storage-test/cpu-snapshot-test
	.storage-test/cpu-snapshot-test

test-gpu:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O2 -I. tests/gpu_vcs_test.cpp -o .storage-test/gpu-vcs-test
	.storage-test/gpu-vcs-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. -Isrc/gui -Isrc/drivers tests/gpu_compositor_test.cpp src/gui/gpu_opaque_coverage.cpp -o .storage-test/gpu-compositor-test
	.storage-test/gpu-compositor-test
	$(CXX) -std=c++20 -O2 -g -no-pie -fsanitize=address,undefined -I. tests/window_glass_test.cpp src/gui/window_glass.cpp -o .storage-test/window-glass-test
	.storage-test/window-glass-test
.PHONY: test-gpu

test-text-input:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/text_input_test.cpp -o .storage-test/text-input-test
	.storage-test/text-input-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. -Isrc/gui tests/terminal_input_test.cpp -o .storage-test/terminal-input-test
	.storage-test/terminal-input-test
.PHONY: test-text-input

test-console:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/console_session_test.cpp -o .storage-test/console-session-test
	.storage-test/console-session-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/tty_idle_test.cpp -o .storage-test/tty-idle-test
	.storage-test/tty-idle-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/console_render_test.cpp -o .storage-test/console-render-test
	.storage-test/console-render-test
.PHONY: test-console

.PHONY: test-app-memory
test-app-memory: $(addprefix build/,$(addsuffix .elf,settings image_viewer screenshot explorer notepad archive_manager extract doom video_player music_player file_search task_manager glass_test)) build/console.elf
	python3 tests/app_memory_budget_test.py

test-resize:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/window_resize_test.cpp -o .storage-test/window-resize-test
	.storage-test/window-resize-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/window_overlay_test.cpp src/gui/overlay_renderer.cpp -o .storage-test/window-overlay-test
	.storage-test/window-overlay-test
.PHONY: test-resize

user/counter.o: user/counter.c
	$(CC) $(USER_CFLAGS) -I. -c $< -o $@

build/counter.elf: user/counter.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/win_test.o: user/win_test.c
	$(CC) $(USER_CFLAGS) -I. -c $< -o $@

user/gpu_test.o user/glass_test.o: user/%.o: user/%.cpp user/native_ui.h src/gui/ui_font.h src/gui/ui_font_data.h src/gui/window_alpha.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/gpu_test.elf build/glass_test.elf: build/%.elf: user/%.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/bundle_demo.o: user/bundle_demo.c user/wizlib.h src/core/wiz.h
	$(CC) $(USER_CFLAGS) -I. -c $< -o $@

build/bundle_demo.elf: user/bundle_demo.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/explorer.o user/archive_manager.o user/extract.o: user/native_dialog.h
user/explorer.o: user/explorer_listing.h user/native_list.h user/explorer_preferences.h src/core/file_exchange_protocol.h
user/archive_manager.o user/extract.o: user/native_list.h
user/settings.o user/image_viewer.o user/screenshot.o user/explorer.o user/notepad.o user/archive_manager.o user/extract.o user/console.o: user/native_memory.h
user/image_viewer.o: user/native_image_heap.h
user/explorer.o user/notepad.o user/archive_manager.o user/extract.o: src/gui/window_input.h

user/explorer.o: user/explorer.cpp user/file_search_engine.h user/zip_create.h user/zip_deflate.h user/zip_archive.h user/native_file_dialog.h user/native_tools.h user/explorer_trash.h user/native_ui.h user/native_audio.h user/native_text.h user/native_controls.h src/fs/fileinfo.h src/gui/window_input.h src/gui/power_icons.h user/wiz_cmd.h src/core/wiz.h src/core/app.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/explorer.elf: user/explorer.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/settings.o: user/settings.cpp user/native_image_heap.h user/native_desktop.h user/native_file_dialog.h user/native_text.h src/gui/image.h src/gui/desktop_protocol.h user/native_audio.h user/native_controls.h user/native_ui.h src/gui/window_alpha.h src/gui/power_icons.h src/fs/fileinfo.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

user/settings.o: user/settings_about.h user/settings_about_view.h src/core/system_about.h src/core/process_info.h user/settings_view.h user/native_dialog.h src/gui/wallpaper.h src/gui/wiz_icon.h src/gui/start_button_visuals.h
user/settings.o: user/settings_network.h user/settings_network_view.h src/net/profile.h src/core/network_abi.h
user/init.o: user/network_devices.h
user/init.o: user/time_shell.h user/native_platform.h src/core/platform_abi.h src/core/utc_time.h
user/explorer.o: src/gui/wiz_icon.h

user/settings.o: user/settings_wifi.h user/wifi_client.h user/wifi/handshake.h user/wifi/frames.h user/native_platform.h src/core/platform_abi.h
user/settings.o: USER_CFLAGS += $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -nostdlibinc -Iuser/tls/libc
build/settings.elf: user/settings.o user/image_codec.o build/wifi/platform.o build/tls/runtime.o build/wifi/libcrypto.a
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

user/screenshot.o: user/screenshot.cpp user/native_save_dialog.h user/native_desktop.h src/gui/desktop_protocol.h user/png_stream.h user/zip_deflate.h user/native_ui.h user/native_file_dialog.h user/native_text.h user/native_controls.h user/native_dialog.h src/gui/ui_font.h src/gui/ui_font_data.h .storage-test/user-config
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

user/screenshot.o: user/screenshot_overlay.h user/snip_selection.h src/gui/selection_outline.h

build/screenshot.elf: user/screenshot.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

user/file_search.o user/archive_manager.o: user/%.o: user/%.cpp user/file_search_engine.h user/native_tools.h user/native_ui.h user/native_text.h user/native_file_dialog.h user/native_audio.h user/zip_archive.h user/archive_stream.h src/fs/fileinfo.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

user/archive_inflate.o: user/archive_inflate.cpp user/archive_stream.h $(wildcard third_party/miniz/*) user/codec_libc/string.h user/codec_libc/stdlib.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -Iuser/codec_libc -c $< -o $@

user/extract.o: user/archive_manager.cpp user/archive_stream.h user/zip_archive.h user/native_tools.h user/native_file_dialog.h user/native_ui.h user/native_text.h .storage-test/user-config
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -DARCHIVE_EXTRACT_DIALOG -I. -c $< -o $@

build/extract.elf: user/extract.o user/archive_inflate.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

build/file_search.elf: user/file_search.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

build/archive_manager.elf: user/archive_manager.o user/archive_inflate.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

test-zip64:
	python3 tests/run_zip64_tests.py

.PHONY: test-zip64

test-desktop-tools:
	python3 tests/run_desktop_tools_tests.py
.PHONY: test-desktop-tools

test-desktop-capture:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/native_memory_test.cpp -o .storage-test/native-memory-test
	.storage-test/native-memory-test
	python3 tests/run_desktop_capture_tests.py
.PHONY: test-desktop-capture

user/explorer.o user/ledger.o user/quill.o user/notepad.o user/file_search.o user/image_viewer.o user/music_player.o user/archive_manager.o user/extract.o: user/office_art.h
user/quill.o user/ledger.o user/notepad.o: user/office_fonts.h user/office_font_data.h user/office_format.h user/office_xml.h
user/quill.o user/ledger.o: user/office_toolbar.h user/office_package.h user/zip_archive.h user/zip_deflate.h user/native_tools.h .storage-test/user-config user/native_ui.h user/native_text.h user/native_file_dialog.h user/native_document.h user/native_controls.h user/native_memory.h src/gui/window_input.h src/gui/ui_font.h src/gui/ui_font_data.h
user/quill.o user/notepad.o: user/quill_rich.h user/native_save_dialog.h user/native_dialog.h user/native_file_dialog.h
user/quill.o: user/notepad.cpp user/quill_view.h user/quill.h user/quill_docx.h
	$(CXX) $(USER_CFLAGS) -O2 -DWYZAR_QUILL -std=c++20 -fno-exceptions -fno-rtti -I. -c user/notepad.cpp -o $@
user/ledger.o: user/native_save_dialog.h user/native_dialog.h user/native_file_dialog.h user/ledger_styles.h user/ledger.cpp user/ledger.h user/ledger_xlsx.h user/ledger_range.h user/ledger_view.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c user/ledger.cpp -o $@
build/quill.elf: user/quill.o user/archive_inflate.o
build/ledger.elf: user/ledger.o user/archive_inflate.o
build/quill.elf build/ledger.elf:
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

user/notepad.o: user/notepad.cpp user/quill_view.h user/quill.h user/office_toolbar.h user/native_ui.h user/native_text.h user/native_file_dialog.h user/native_controls.h src/gui/power_icons.h src/fs/fileinfo.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

user/task_manager.o: user/task_manager.cpp user/task_usage.h user/native_ui.h src/core/process_info.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/task_manager.elf: user/task_manager.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

build/notepad.elf: user/notepad.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

user/image_viewer.o: user/image_viewer.cpp user/native_ui.h user/native_file_dialog.h user/native_text.h user/native_controls.h src/gui/power_icons.h src/gui/image.h src/gui/ui_font.h src/gui/ui_font_data.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

user/image_codec.o: src/gui/image.cpp src/gui/image.h third_party/stb/stb_image.h user/codec_libc/string.h user/codec_libc/stdlib.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -Iuser/codec_libc -c $< -o $@

build/image_viewer.elf: user/image_viewer.o user/image_codec.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^

test-image-viewer:
	python3 tests/run_image_viewer_tests.py

test-user-entry:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O2 tests/user_entry_stack_test.cpp -o .storage-test/user-entry-stack-test
	.storage-test/user-entry-stack-test

.PHONY: test-user-entry
.PHONY: test-image-viewer

test-user-memory:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/user_address_space_test.cpp -o .storage-test/user-address-space-test
	.storage-test/user-address-space-test
.PHONY: test-user-memory

user/console.o: user/console.cpp user/native_ui.h src/gui/font8x8_basic.h
	$(CXX) $(USER_CFLAGS) -std=c++20 -fno-exceptions -fno-rtti -I. -c $< -o $@

build/console.elf: user/console.o
	mkdir -p build
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

build/win_test.elf: user/win_test.o
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $<

initrd.tar: assets/about-notices.txt assets/apps/bundled.txt assets/apps/helpers.txt $(HELPER_PACKAGES) build/init.elf build/fn_diag.elf build/fn_special_diag.elf build/power_diag.elf build/mp3_player.elf build/counter.elf build/win_test.elf build/gpu_test.elf build/console.elf $(PACKAGES) assets/fonts/webcore/DejaVu-LICENSE assets/fonts/selawik/LICENSE.txt assets/fonts/selawik/selawk.ttf $(wildcard assets/icons/hicolor/*/apps/*.png) third_party/stb/LICENSE third_party/minimp3/LICENSE third_party/miniz/LICENSE third_party/doomgeneric/LICENSE third_party/opal/LICENSE.txt third_party/uacpi/LICENSE third_party/tinysoundfont/LICENSE third_party/timgm6mb/TimGM6mb.sf2 third_party/timgm6mb/COPYRIGHT.txt third_party/timgm6mb/COPYING .storage-test/doom-data-config $(DOOM_WAD) $(DOOM_WAD_LICENSE) Makefile
	rm -rf initrd_root
	mkdir -p initrd_root/bin
	cp build/init.elf initrd_root/bin/
	cp build/counter.elf initrd_root/bin/
	cp build/win_test.elf initrd_root/bin/
	cp build/gpu_test.elf initrd_root/bin/
	mkdir -p initrd_root/share/samples
	cp $(PACKAGES) initrd_root/share/samples/
	cp $(BUNDLED_PACKAGES) initrd_root/bin/
	mkdir -p initrd_root/share/system
	cp $(HELPER_PACKAGES) build/browser/webcore-page.elf initrd_root/share/system/
	cp build/mp3_player.elf initrd_root/share/system/
	cp build/fn_diag.elf build/fn_special_diag.elf initrd_root/share/system/
	cp build/power_diag.elf initrd_root/share/system/
	cp build/console.elf initrd_root/share/system/
	mkdir -p initrd_root/share/fonts
	cp assets/fonts/selawik/LICENSE.txt initrd_root/share/fonts/selawik.txt
	cp assets/fonts/webcore/DejaVu-LICENSE initrd_root/share/fonts/DejaVu.txt
	cp assets/about-notices.txt initrd_root/share/about-notices.txt
	cp assets/fonts/selawik/selawk.ttf initrd_root/share/fonts/selawk.ttf
	mkdir -p initrd_root/share/icons
	cp -r assets/icons/hicolor initrd_root/share/icons/
	cp third_party/miniz/LICENSE initrd_root/share/miniz-license.txt
	cp third_party/stb/LICENSE initrd_root/share/stb-image-license.txt
	cp third_party/minimp3/LICENSE initrd_root/share/minimp3-license.txt
	cp third_party/doomgeneric/LICENSE initrd_root/share/doomgeneric-license.txt
	cp third_party/opal/LICENSE.txt initrd_root/share/opal-license.txt
	cp third_party/uacpi/LICENSE initrd_root/share/uacpi-license.txt
	cp third_party/iwl8265/LICENCE.iwlwifi_firmware initrd_root/share/iwl8265-firmware-license.txt
	cp third_party/iwl8265/DRIVER-NOTICES.txt initrd_root/share/iwl8265-driver-notices.txt
	cp third_party/iwl8265/UPSTREAM.json initrd_root/share/iwl8265-firmware-provenance.json
	mkdir -p initrd_root/share/doom
	cp third_party/timgm6mb/TimGM6mb.sf2 initrd_root/share/doom/
	cp third_party/timgm6mb/COPYRIGHT.txt initrd_root/share/doom/TimGM6mb-COPYRIGHT.txt
	cp third_party/timgm6mb/COPYING initrd_root/share/doom/TimGM6mb-COPYING.txt
	cp third_party/tinysoundfont/LICENSE initrd_root/share/tinysoundfont-license.txt
	$(if $(DOOM_WAD),mkdir -p initrd_root/share/doom && cp "$(DOOM_WAD)" initrd_root/share/doom/)
	$(if $(DOOM_WAD_LICENSE),mkdir -p initrd_root/share/doom && cp "$(DOOM_WAD_LICENSE)" initrd_root/share/doom/IWAD-LICENSE.txt)
	tar -cf initrd.tar --format=ustar -C initrd_root .

iso: all usb-image
	rm -rf iso_root
	mkdir -p iso_root/boot

	cp wyzar iso_root/boot/
	cp build/init.elf iso_root/boot/
	cp initrd.tar iso_root/boot/
	cp limine.conf iso_root/               # <-- config must be named limine.conf
	cp limine/limine-bios.sys iso_root/boot/
	cp limine/limine-bios-cd.bin limine/limine-uefi-cd.bin iso_root/

	xorriso -as mkisofs -b limine-bios-cd.bin \
	  -no-emul-boot -boot-load-size 4 -boot-info-table \
	  --efi-boot limine-uefi-cd.bin \
	  -efi-boot-part --efi-boot-image --protective-msdos-label \
	  iso_root -o wyzar.iso

	-$(LIMINE_BIN) bios-install wyzar.iso || limine/limine.exe bios-install wyzar.iso || true


# Each ISO build refreshes USB boot/system files; user data and settings survive.
PERSIST_DISK ?= wyzar-usb.img
# Prefer a supplied firmware file; WSL installations commonly provide this path.
OVMF ?= $(firstword $(wildcard OVMF.fd /usr/share/OVMF/OVMF_CODE.fd))
QEMU_NET ?= -nic none
# Expose the emulated random instructions needed for TLS. Physical CPUs are
# still checked at runtime; selecting a CPU without a source fails closed.
QEMU_CPU ?= max
.PHONY: run-network test-network-qemu
run-network: QEMU_NET = -netdev user,id=network -device rtl8139,netdev=network
run-network: run
test-network-qemu: all
	python3 tests/qemu_network_irq_test.py
	python3 tests/qemu_network_test.py
	python3 tests/qemu_network_services_test.py
	python3 tests/qemu_socket_test.py
	python3 tests/qemu_network_settings_test.py
ROOT_MIB ?=
# Firmware is staged locally. A fresh checkout still builds without it.
GB203 ?= $(if $(filter 1,$(GPU)),auto,0)
DEBUG ?= 0
ifneq ($(filter $(DEBUG),0 1),$(DEBUG))
$(error DEBUG must be 0 or 1)
endif
FRESH ?= 0
ifeq ($(FRESH),1)
USB_IMAGE_FLAGS = --fresh
else
USB_IMAGE_FLAGS = --update-boot
endif
ifeq ($(DEBUG),1)
USB_IMAGE_FLAGS += --debug
endif
ifeq ($(GB203),auto)
USB_IMAGE_FLAGS += --gb203-auto
else ifeq ($(GB203),1)
USB_IMAGE_FLAGS += --gb203
else ifneq ($(GB203),0)
$(error GB203 must be auto, 0 or 1)
endif

QEMU_RAM ?= 1536M
run: iso
	$(if $(OVMF),,$(error No OVMF firmware found; set OVMF=/path/to/OVMF_CODE.fd))
	qemu-system-x86_64 \
		-machine q35 \
		-cpu $(QEMU_CPU) \
		-m $(QEMU_RAM) \
		-bios $(OVMF) \
		-drive if=none,id=bootcd,media=cdrom,readonly=on,file=wyzar.iso \
		-device ide-cd,drive=bootcd,bootindex=1 \
		-rtc base=localtime \
		-no-reboot \
		-no-shutdown \
		-device qemu-xhci,id=xhci \
		-device usb-mouse \
		-device usb-kbd \
		$(QEMU_NET) \
		-drive if=none,id=stick,format=raw,file=$(PERSIST_DISK) \
		-device usb-storage,drive=stick,bootindex=2

# Analog audio diagnostic backend. QEMU host output uses its selected backend;
# e.g. make run-audio QEMU_AUDIO='-audiodev pa,id=audio'.
QEMU_AUDIO ?= -audiodev driver=none,id=audio
run-audio: iso
	$(if $(OVMF),,$(error No OVMF firmware found; set OVMF=/path/to/OVMF_CODE.fd))
	qemu-system-x86_64 -machine q35 -cpu $(QEMU_CPU) -m $(QEMU_RAM) -bios $(OVMF) \
		-drive if=none,id=bootcd,media=cdrom,readonly=on,file=wyzar.iso \
		-device ide-cd,drive=bootcd,bootindex=1 \
		-device qemu-xhci,id=xhci -device usb-kbd -device usb-mouse \
		-drive if=none,id=stick,format=raw,file=$(PERSIST_DISK) \
		-device usb-storage,drive=stick,bootindex=2 \
		$(QEMU_AUDIO) -device intel-hda -device hda-duplex,audiodev=audio \
		-no-reboot -no-shutdown -rtc base=localtime

test-audio:
	mkdir -p .storage-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/hid_media_report_test.cpp -o .storage-test/hid-media-report-test
	.storage-test/hid-media-report-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/hda_topology_test.cpp -o .storage-test/hda-topology-test
	.storage-test/hda-topology-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/hda_command_test.cpp -o .storage-test/hda-command-test
	.storage-test/hda-command-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/hda_link_test.cpp -o .storage-test/hda-link-test
	.storage-test/hda-link-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/thinkpad_audio_test.cpp -o .storage-test/thinkpad-audio-test
	.storage-test/thinkpad-audio-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/audio_stream_test.cpp -o .storage-test/audio-stream-test
	.storage-test/audio-stream-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/pcm_mixer_test.cpp -o .storage-test/pcm-mixer-test
	.storage-test/pcm-mixer-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/volume_popup_test.cpp -o .storage-test/volume-popup-test
	.storage-test/volume-popup-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/fn_trace_test.cpp -o .storage-test/fn-trace-test
	.storage-test/fn-trace-test

.PHONY: run-audio test-audio
	


clean:
	rm -rf build/tls build/https.elf build/browser build/browser.elf build/webpaint.elf build/webcontent.elf
	rm -f user/screenshot.o build/screenshot.elf
	rm -f build/video_player.elf video_player.wiz
	rm -rf build/video
	rm -f build/doom.elf doom.wiz
	rm -rf build/doom
	rm -f user/extract.o build/extract.elf
	rm -f user/file_search.o user/archive_manager.o user/archive_inflate.o build/file_search.elf build/archive_manager.elf
	rm -f user/fn_diag.o build/fn_diag.elf user/fn_special_diag.o build/fn_special_diag.elf
	rm -f user/power_diag.o build/power_diag.elf
	rm -f user/mp3_player.o build/mp3_player.elf
	rm -f user/music_player.o build/music_player.elf music_player.wiz
	rm -f user/gpu_test.o build/gpu_test.elf user/glass_test.o build/glass_test.elf
	rm -f user/image_viewer.o user/image_codec.o build/image_viewer.elf image_viewer.wiz
	rm -rf iso_root initrd_root $(PACKAGE_DIR) build/console.elf $(OBJ) $(OBJ:.o=.d) $(EXT4_OBJ) $(EXT4_OBJ:.o=.d) user/init.o user/counter.o user/win_test.o user/bundle_demo.o user/explorer.o user/settings.o user/notepad.o user/task_manager.o user/console.o wyzar wyzar.iso myos myos.iso build/init.elf build/counter.elf build/win_test.elf build/bundle_demo.elf build/explorer.elf build/settings.elf build/notepad.elf build/quill.elf build/ledger.elf user/quill.o user/ledger.o build/task_manager.elf counter.wiz win_test.wiz bundle_demo.wiz initrd.tar

# Refresh boot files and bundled system apps, preserving user files/settings.
usb-image: all
	python3 tools/make_usb_image.py --output "$(PERSIST_DISK)" $(USB_IMAGE_FLAGS) $(if $(ROOT_MIB),--root-mib $(ROOT_MIB),)

# Boot directly from the USB image (uses its embedded kernel/initrd).
run-usb: usb-image
	$(if $(OVMF),,$(error No OVMF firmware found; set OVMF=/path/to/OVMF_CODE.fd))
	qemu-system-x86_64 -machine q35 -cpu $(QEMU_CPU) -m $(QEMU_RAM) -bios $(OVMF) \
		-device qemu-xhci,id=xhci -device usb-kbd -device usb-mouse \
		-drive if=none,id=stick,format=raw,file=$(PERSIST_DISK) \
		-device usb-storage,drive=stick,bootindex=1 -rtc base=localtime

.PHONY: usb-image run-usb gb203-image test-gb203
test-gb203: $(VAULT_OBJ)
	python3 tests/gb203_bundle_test.py
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/gb203_layers_test.cpp src/gui/window_shadow.cpp src/gui/alpha_renderer.cpp -o .storage-test/gb203-layers
	.storage-test/gb203-layers
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_upload_test.cpp -o .storage-test/gb203-upload
	.storage-test/gb203-upload
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_bar1_test.cpp -o .storage-test/gb203-bar1
	.storage-test/gb203-bar1
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_rm_test.cpp src/gui/window_glass.cpp -o .storage-test/gb203-rm-test
	.storage-test/gb203-rm-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_fsp_test.cpp -o .storage-test/gb203-fsp-test
	.storage-test/gb203-fsp-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/amd_ivrs_test.cpp -o .storage-test/amd-ivrs-test
	.storage-test/amd-ivrs-test
	cd .storage-test/nvref/gb203 && sha256sum -c ../../../tools/gb203-570.144.sha256
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_firmware_test.cpp $(VAULT_OBJ) -o .storage-test/gb203-test
	.storage-test/gb203-test

GB203_IMAGE ?= wyzar-gb203-17c.img
gb203-image: all test-gb203
	python3 tools/make_usb_image.py --output $(GB203_IMAGE) --gb203 --gb203-test --root-mib 256 --update-boot
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/gb203_trace_test.cpp -o .storage-test/gb203-trace-test
	.storage-test/gb203-trace-test $(GB203_IMAGE)

# Generated atlas is checked in; this target alone requires system libfreetype6.
font-atlas:
	python3 tools/bake_ui_font.py

.PHONY: font-atlas

# Independent firmware diagnostic. Keep the normal Limine boot path intact.
.PHONY: test-secure-boot
test-secure-boot: all build/tpmcheck.efi
	python3 tests/qemu_secure_boot_test.py

.PHONY: tpm-probe
tpm-probe: build/tpm-probe.img

EFI_HASH = build/efi-sha1.obj build/efi-sha256.obj
build/vault/box.o: src/core/wifi_box.c
build/vault/%.o: $(TLS_CRYPTO)/drivers/builtin/src/%.c
$(VAULT_OBJ): user/wifi/crypto_config.h Makefile
	@mkdir -p build/vault
	$(CC) $(CFLAGS) -O2 -std=c11 -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -DPSA_WANT_ALG_CHACHA20_POLY1305=1 -DPSA_WANT_KEY_TYPE_CHACHA20=1 -c $(if $(filter %/box.o,$@),src/core/wifi_box.c,$(TLS_CRYPTO)/drivers/builtin/src/$(@F:.o=.c)) -o $@
build/efi-%.obj: $(TLS_CRYPTO)/drivers/builtin/src/%.c user/wifi/crypto_config.h Makefile
	@mkdir -p build
	$(CC) -target x86_64-pc-windows-msvc -U_MSC_VER -O2 -ffreestanding -fno-stack-protector -mno-red-zone -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -c $< -o $@

build/wyzarboot.efi: EFI_STAGE_FLAGS=-DWYZAR_USB_STAGE
build/profiles.efi: EFI_STAGE_FLAGS=-DWYZAR_USB_STAGE -DWYZAR_PROFILES
build/tpmcheck.efi build/wyzarboot.efi build/profiles.efi: tools/tpm_probe_efi.cpp src/arch/tpm_capability.h src/arch/tpm_handoff.h src/arch/wifi_tpm_key.h
	@mkdir -p build
	$(CXX) $(EFI_STAGE_FLAGS) -target x86_64-pc-windows-msvc -I. -std=c++20 -O2 -ffreestanding -fno-stack-protector -fno-exceptions -fno-rtti -mno-red-zone -c $< -o $(@:.efi=.obj)
	lld-link /nodefaultlib /machine:x64 /subsystem:efi_application /entry:efi_main /out:$@ $(@:.efi=.obj) $(EFI_HASH)
build/tpmcheck.efi build/wyzarboot.efi build/profiles.efi: $(EFI_HASH) src/arch/tpm_replay.h
.PHONY: profiles-image
profiles-image: all build/profiles.efi
	python3 tools/make_usb_image.py --profiles --output wyzar-usb-profiles.img --update-boot
.PHONY: test-profiles
test-profiles: $(VAULT_OBJ)
	@mkdir -p .storage-test
	$(CXX) -std=c++20 -no-pie -fsanitize=address,undefined -I. tests/wifi_profiles_test.cpp $(VAULT_OBJ) -o .storage-test/wifi-profiles
	.storage-test/wifi-profiles
	$(CXX) -std=c++20 -no-pie -fsanitize=address,undefined -I. tests/wifi_store_test.cpp $(VAULT_OBJ) -o .storage-test/wifi-store
	.storage-test/wifi-store
	python3 tests/wifi_key_test.py

build/tpm-probe.img: build/tpmcheck.efi tools/make_tpm_probe.py tools/make_usb_image.py
	python3 tools/make_tpm_probe.py
