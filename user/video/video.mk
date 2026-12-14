# Offline, pinned H.264/AAC/MOV decoder and native video application.
NASM ?= $(if $(wildcard .storage-test/tools/nasm),.storage-test/tools/nasm,nasm)
include third_party/ffmpeg/sources.mk
include third_party/musl-math/sources.mk
VIDEO_FLAGS = -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -mno-red-zone -ffunction-sections -fdata-sections
FFMPEG_FLAGS = $(VIDEO_FLAGS) -std=c17 -D_ISOC11_SOURCE -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_POSIX_C_SOURCE=200112 -D_XOPEN_SOURCE=600 -DHAVE_AV_CONFIG_H -Ithird_party/ffmpeg -Ithird_party/ffmpeg/compat/stdbit -Wno-deprecated-declarations
VIDEO_MATH_FLAGS = $(VIDEO_FLAGS) -std=c99 -nostdinc -frounding-math -fno-strict-aliasing -D_XOPEN_SOURCE=700 -Ithird_party/musl-math/arch/x86_64 -Ithird_party/musl-math/arch/generic -Ithird_party/musl-math/src/include -Ithird_party/musl-math/src/internal -Ithird_party/musl-math/obj/include -Ithird_party/musl-math/include
VIDEO_CODEC_OBJS = $(addprefix build/video/,$(addsuffix .o,$(basename $(FFMPEG_SOURCES))))
VIDEO_MATH_OBJS = $(addprefix build/video/,$(addsuffix .o,$(basename $(VIDEO_MATH_SOURCES))))
build/video/third_party/ffmpeg/libavcodec/h264dec.o: FFMPEG_FLAGS += -DWYZ_AVC
build/video/third_party/ffmpeg/%.o: third_party/ffmpeg/%.c
	@mkdir -p $(dir $@)
	$(CC) $(FFMPEG_FLAGS) -MMD -MP -c $< -o $@
build/video/third_party/ffmpeg/%.o: third_party/ffmpeg/%.asm third_party/ffmpeg/config.asm
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -Ithird_party/ffmpeg/ -Pthird_party/ffmpeg/config.asm -DARCH_X86_64=1 -MD $(@:.o=.d) -MT $@ $< -o $@
build/video/third_party/musl-math/%.o: third_party/musl-math/%.c
	@mkdir -p $(dir $@)
	$(CC) $(VIDEO_MATH_FLAGS) -MMD -MP -c $< -o $@
build/video/third_party/musl-math/%.o: third_party/musl-math/%.s
	@mkdir -p $(dir $@)
	$(CC) -target x86_64-elf -c $< -o $@
build/video/player.o: user/video/player.cpp user/video/media.h .storage-test/user-config
	@mkdir -p $(dir $@)
	$(CXX) $(USER_CFLAGS) -O2 -ffunction-sections -fdata-sections -std=c++20 -fno-exceptions -fno-rtti -I. -MMD -MP -c $< -o $@
build/video/runtime.o: user/video/runtime.c user/doom/runtime.c
	@mkdir -p $(dir $@)
	$(CC) $(VIDEO_FLAGS) -Iuser/doom/libc -MMD -MP -c $< -o $@
build/video/media.o build/video/ffplatform.o: build/video/%.o: user/video/%.c user/video/media.h
	@mkdir -p $(dir $@)
	$(CC) $(FFMPEG_FLAGS) -MMD -MP -c $< -o $@
build/video_player.elf: build/video/player.o build/video/runtime.o build/video/media.o build/video/ffplatform.o $(VIDEO_CODEC_OBJS) $(VIDEO_MATH_OBJS)
	$(LD) -nostdlib --gc-sections -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^
-include $(VIDEO_CODEC_OBJS:.o=.d) $(VIDEO_MATH_OBJS:.o=.d) $(wildcard build/video/*.d)
.PHONY: test-video
test-video:
	python3 tests/run_video_tests.py
