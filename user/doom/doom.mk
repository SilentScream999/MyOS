# Doomgeneric engine, pinned and vendored; no host libc or SDL dependency.
DOOM_WAD ?=
DOOM_WAD_LICENSE ?=
.storage-test/doom-data-config: FORCE_USER_CONFIG
	@mkdir -p .storage-test
	@printf '%s\n' '$(DOOM_WAD)' '$(DOOM_WAD_LICENSE)' > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@
DOOM_ENGINE_NAMES := dummy am_map doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode d_net f_finale f_wipe g_game hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer memio m_argv m_bbox m_cheat m_config m_controls m_fixed m_menu m_misc m_random p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg p_setup p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum w_file w_main w_wad z_zone i_input i_video doomgeneric
DOOM_OBJS := $(addprefix build/doom/,$(addsuffix .o,$(DOOM_ENGINE_NAMES))) build/doom/runtime.o build/doom/platform.o build/doom/sound.o build/doom/music.o build/doom/gm.o build/doom/wad.o build/doom/opal.o
DOOM_FLAGS := $(USER_CFLAGS) -O2 -Iuser/doom/libc -Ithird_party/doomgeneric -I. -DFEATURE_SOUND -DWYZAROS -DDOOMGENERIC_RESX=640 -DDOOMGENERIC_RESY=400 -ffunction-sections -fdata-sections
$(DOOM_OBJS): .storage-test/user-config
build/doom/%.o: third_party/doomgeneric/%.c
	@mkdir -p build/doom
	$(CC) $(DOOM_FLAGS) -std=gnu11 -MMD -MP -c $< -o $@
build/doom/runtime.o build/doom/sound.o build/doom/music.o build/doom/gm.o build/doom/wad.o: build/doom/%.o: user/doom/%.c
	@mkdir -p build/doom
	$(CC) $(DOOM_FLAGS) -std=gnu11 -MMD -MP -c $< -o $@
build/doom/runtime.o: DOOM_FLAGS += -DDOOM_HEAP_DYNAMIC
build/doom/runtime.o: user/doom/doom.mk
build/doom/opal.o: third_party/opal/opal.c third_party/opal/opal.h
	@mkdir -p build/doom
	$(CC) $(DOOM_FLAGS) -std=gnu11 -MMD -MP -c $< -o $@
build/doom/platform.o: user/doom/platform.cpp
	@mkdir -p build/doom
	$(CXX) $(DOOM_FLAGS) -std=c++20 -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@
build/doom.elf: $(DOOM_OBJS)
	$(LD) -nostdlib --gc-sections -z max-page-size=0x1000 -Ttext=0x400000 -o $@ $^
-include $(DOOM_OBJS:.o=.d)
.PHONY: test-doom
test-doom:
	python3 tests/run_doom_tests.py
