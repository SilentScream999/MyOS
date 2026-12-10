src/kernel.o: src/kernel.cpp src/core/helpers.h src/core/structures.h \
  src/core/string.h src/gui/framebufferstuff.h src/gui/font8x8_basic.h \
  src/core/klog.h src/gui/damage.h limine.h src/drivers/xhci_legacy.h \
  src/arch/pagingstuff.h src/arch/user_address_space.h \
  src/arch/../core/irq_spinlock.h src/core/spinlock.h \
  src/core/cpu_local.h src/core/cpu_idle.h src/core/process_info.h \
  src/arch/../core/kernel_gate.h src/core/stall_metrics.h \
  src/drivers/usbhelpers.h src/core/scheduler.h src/core/task.h \
  src/core/heap.h src/fs/vfs.h src/fs/fileinfo.h src/arch/gdt.h \
  src/core/scheduler_deadline.h src/core/kernel_gate.h \
  src/drivers/block.h src/drivers/xhci_port_state.h \
  src/drivers/usb_hub_poll_policy.h src/drivers/usb_hub_transfer.h \
  src/drivers/usb_hub_protocol.h src/drivers/usb_probe_budget.h \
  src/drivers/usb_storage.h src/drivers/scsi_retry.h \
  src/drivers/usb_storage_completion.h src/drivers/logitech_g502.h \
  src/drivers/hid_pointer_setup.h src/drivers/hid_mouse_report.h \
  src/drivers/hid_media_report.h src/drivers/audio_events.h \
  src/drivers/game_keys.h src/drivers/usb_hub_watch.h \
  src/drivers/usb_hub_async.h src/drivers/usb_root_ports.h \
  src/drivers/../core/frame_gap_trace.h src/drivers/usb_device_tree.h \
  src/arch/idt.h src/arch/fp_context.h src/arch/msr_probe.h \
  src/arch/cpu_power.h src/arch/cpu_power_policy.h \
  src/arch/../drivers/power_diag.h src/arch/irq.h src/arch/timer.h \
  src/arch/rtc.h src/core/tty.h src/core/terminal.h src/arch/acpi.h \
  src/core/syscall.h src/core/app.h src/gui/wm.h src/gui/graphics.h \
  src/drivers/mouse.h src/gui/surface.h src/gui/visibility.h \
  src/gui/gpu_compositor.h src/drivers/gpu_perf.h \
  src/drivers/gpu_launch_trace.h src/drivers/gpu_execution_timing.h \
  src/drivers/gpu_workload.h src/drivers/gpu_display_timing.h \
  src/gui/gpu_opaque_coverage.h src/gui/gpu_deferred_alpha.h \
  src/gui/published_pixels.h src/gui/gpu_occlusion_metrics.h \
  src/gui/window_alpha.h src/gui/window_glass.h src/gui/alpha_renderer.h \
  src/gui/smp_compositor.h src/gui/../arch/smp.h \
  src/arch/../core/scheduler.h src/arch/../core/cpu_mailbox.h \
  src/gui/parallel_alpha.h src/gui/window_shadow.h src/gui/title_bar.h \
  src/gui/ui_font.h src/gui/ui_font_data.h src/gui/image.h \
  src/gui/gpu_presentation.h src/gui/window_overlay.h \
  src/gui/drag_badge.h src/gui/cursor_shape.h \
  src/gui/selection_outline.h src/gui/../core/frame_gap_trace.h \
  src/gui/truetype.h src/gui/resources.h src/gui/../core/app.h \
  src/gui/../core/wiz.h src/gui/window_resize.h src/gui/window_input.h \
  src/gui/relative_input.h src/gui/window_decorations.h \
  src/gui/overlay_renderer.h src/gui/power_icons.h \
  src/gui/volume_popup.h src/gui/battery_icon.h \
  src/gui/desktop_protocol.h src/gui/../drivers/audio_volume.h \
  src/gui/../drivers/battery.h src/gui/clipboard_icons.h \
  src/core/text_clipboard.h src/gui/../core/file_exchange.h \
  src/core/file_exchange_protocol.h src/gui/wallpaper.h \
  src/gui/popup_cache.h src/gui/taskbar.h src/gui/taskbar_layout.h \
  src/gui/desktop_service.h src/core/app_console.h src/drivers/hda.h \
  src/drivers/hda_topology.h src/drivers/hda_command.h \
  src/drivers/hda_link.h src/drivers/thinkpad_audio.h \
  src/drivers/thinkpad_ec_protocol.h \
  src/drivers/thinkpad_hotkey_profile.h src/drivers/thinkpad_smi.h \
  src/drivers/acpi_mode.h src/drivers/audio_hotkeys.h \
  src/drivers/fn_probe.h src/drivers/fn_trace.h \
  src/drivers/audio_volume.h src/drivers/hda_pcm_ring.h \
  src/drivers/pcm_mixer.h src/drivers/hda_pcm.h src/core/firmware_diag.h \
  src/drivers/power_diag.h src/fs/file_operations.h src/gui/game_input.h \
  src/core/user_arena.h src/fs/ramfs.h src/fs/file_time.h \
  src/fs/../arch/rtc.h src/fs/recovery.h src/arch/boot_module.h \
  src/arch/../../limine.h src/fs/ext4_vfs.h \
  third_party/lwext4/include/ext4.h \
  third_party/lwext4/include/ext4_config.h \
  third_party/lwext4/include/ext4_types.h \
  third_party/lwext4/include/ext4_blockdev.h \
  third_party/lwext4/include/ext4_bcache.h \
  third_party/lwext4/include/misc/tree.h \
  third_party/lwext4/include/misc/../ext4_config.h \
  third_party/lwext4/include/misc/queue.h \
  third_party/lwext4/include/ext4_errno.h \
  third_party/lwext4/include/ext4_oflags.h \
  third_party/lwext4/include/ext4_debug.h src/fs/ext4_libc/inttypes.h \
  src/fs/usb_autogrow.h src/fs/storage_policy.h \
  third_party/lwext4/include/ext4_mkfs.h \
  third_party/lwext4/include/ext4_fs.h \
  third_party/lwext4/include/ext4_misc.h src/fs/fat32_vfs.h \
  src/fs/fat_time.h third_party/fatfs/ff.h third_party/fatfs/ffconf.h \
  third_party/fatfs/diskio.h src/fs/tar.h src/core/exec.h \
  src/core/../drivers/gpu_launch_trace.h src/core/elf.h src/core/wiz.h \
  src/core/frame_gap_trace.h src/drivers/intel_gpu.h \
  src/drivers/gpu_cmds.h src/drivers/gpu_scene_commands.h \
  src/drivers/gpu_address_space.h src/drivers/gpu_mapping_cache.h \
  src/drivers/gpu_display.h src/drivers/gpu_cursor.h \
  src/drivers/../gui/cursor_shape.h src/drivers/gpu_avc_probe.h \
  src/drivers/../core/avc.h src/drivers/gpu_video_surfaces.h \
  src/drivers/gpu_kbl_clock.h src/drivers/gpu_vcs_test.h \
  src/drivers/gpu_avc_runtime.h src/drivers/intel_render.h \
  src/drivers/gpu_render_commands.h src/drivers/gpu_gen9_pipeline.h \
  src/drivers/gen9_glass_shader.h src/drivers/gen9_video_shader.h \
  src/drivers/gpu_render_reset.h src/drivers/gpu_gen9_workarounds.h \
  src/drivers/gpu_upload_cache.h src/drivers/gpu_upload_storage.h \
  src/drivers/gpu_alpha_coverage.h src/drivers/gpu_alpha_tail_wait.h \
  src/drivers/gpu_video_present.h src/drivers/../core/video_present.h \
  src/arch/apic_timer.h src/core/smp_foundation_test.h \
  src/drivers/power_diag_collect.h src/drivers/battery_acpi.h \
  third_party/uacpi/include/uacpi/uacpi.h \
  third_party/uacpi/include/uacpi/types.h \
  third_party/uacpi/include/uacpi/status.h \
  third_party/uacpi/include/uacpi/internal/compiler.h \
  third_party/uacpi/include/uacpi/platform/compiler.h \
  third_party/uacpi/include/uacpi/platform/types.h \
  third_party/uacpi/include/uacpi/helpers.h \
  third_party/uacpi/include/uacpi/platform/arch_helpers.h \
  third_party/uacpi/include/uacpi/platform/atomic.h \
  third_party/uacpi/include/uacpi/platform/config.h \
  third_party/uacpi/include/uacpi/log.h \
  third_party/uacpi/include/uacpi/kernel_api.h \
  third_party/uacpi/include/uacpi/namespace.h \
  third_party/uacpi/include/uacpi/utilities.h \
  third_party/uacpi/include/uacpi/resources.h \
  third_party/uacpi/include/uacpi/opregion.h \
  third_party/uacpi/include/uacpi/context.h src/drivers/battery.h \
  src/drivers/battery_ec_wait.h src/gui/boot_splash.h \
  src/drivers/synaptics.h src/drivers/scroll_accumulator.h \
  src/drivers/ps2kb.h

src/core/helpers.h:

src/core/structures.h:

src/core/string.h:

src/gui/framebufferstuff.h:

src/gui/font8x8_basic.h:

src/core/klog.h:

src/gui/damage.h:

limine.h:

src/drivers/xhci_legacy.h:

src/arch/pagingstuff.h:

src/arch/user_address_space.h:

src/arch/../core/irq_spinlock.h:

src/core/spinlock.h:

src/core/cpu_local.h:

src/core/cpu_idle.h:

src/core/process_info.h:

src/arch/../core/kernel_gate.h:

src/core/stall_metrics.h:

src/drivers/usbhelpers.h:

src/core/scheduler.h:

src/core/task.h:

src/core/heap.h:

src/fs/vfs.h:

src/fs/fileinfo.h:

src/arch/gdt.h:

src/core/scheduler_deadline.h:

src/core/kernel_gate.h:

src/drivers/block.h:

src/drivers/xhci_port_state.h:

src/drivers/usb_hub_poll_policy.h:

src/drivers/usb_hub_transfer.h:

src/drivers/usb_hub_protocol.h:

src/drivers/usb_probe_budget.h:

src/drivers/usb_storage.h:

src/drivers/scsi_retry.h:

src/drivers/usb_storage_completion.h:

src/drivers/logitech_g502.h:

src/drivers/hid_pointer_setup.h:

src/drivers/hid_mouse_report.h:

src/drivers/hid_media_report.h:

src/drivers/audio_events.h:

src/drivers/game_keys.h:

src/drivers/usb_hub_watch.h:

src/drivers/usb_hub_async.h:

src/drivers/usb_root_ports.h:

src/drivers/../core/frame_gap_trace.h:

src/drivers/usb_device_tree.h:

src/arch/idt.h:

src/arch/fp_context.h:

src/arch/msr_probe.h:

src/arch/cpu_power.h:

src/arch/cpu_power_policy.h:

src/arch/../drivers/power_diag.h:

src/arch/irq.h:

src/arch/timer.h:

src/arch/rtc.h:

src/core/tty.h:

src/core/terminal.h:

src/arch/acpi.h:

src/core/syscall.h:

src/core/app.h:

src/gui/wm.h:

src/gui/graphics.h:

src/drivers/mouse.h:

src/gui/surface.h:

src/gui/visibility.h:

src/gui/gpu_compositor.h:

src/drivers/gpu_perf.h:

src/drivers/gpu_launch_trace.h:

src/drivers/gpu_execution_timing.h:

src/drivers/gpu_workload.h:

src/drivers/gpu_display_timing.h:

src/gui/gpu_opaque_coverage.h:

src/gui/gpu_deferred_alpha.h:

src/gui/published_pixels.h:

src/gui/gpu_occlusion_metrics.h:

src/gui/window_alpha.h:

src/gui/window_glass.h:

src/gui/alpha_renderer.h:

src/gui/smp_compositor.h:

src/gui/../arch/smp.h:

src/arch/../core/scheduler.h:

src/arch/../core/cpu_mailbox.h:

src/gui/parallel_alpha.h:

src/gui/window_shadow.h:

src/gui/title_bar.h:

src/gui/ui_font.h:

src/gui/ui_font_data.h:

src/gui/image.h:

src/gui/gpu_presentation.h:

src/gui/window_overlay.h:

src/gui/drag_badge.h:

src/gui/cursor_shape.h:

src/gui/selection_outline.h:

src/gui/../core/frame_gap_trace.h:

src/gui/truetype.h:

src/gui/resources.h:

src/gui/../core/app.h:

src/gui/../core/wiz.h:

src/gui/window_resize.h:

src/gui/window_input.h:

src/gui/relative_input.h:

src/gui/window_decorations.h:

src/gui/overlay_renderer.h:

src/gui/power_icons.h:

src/gui/volume_popup.h:

src/gui/battery_icon.h:

src/gui/desktop_protocol.h:

src/gui/../drivers/audio_volume.h:

src/gui/../drivers/battery.h:

src/gui/clipboard_icons.h:

src/core/text_clipboard.h:

src/gui/../core/file_exchange.h:

src/core/file_exchange_protocol.h:

src/gui/wallpaper.h:

src/gui/popup_cache.h:

src/gui/taskbar.h:

src/gui/taskbar_layout.h:

src/gui/desktop_service.h:

src/core/app_console.h:

src/drivers/hda.h:

src/drivers/hda_topology.h:

src/drivers/hda_command.h:

src/drivers/hda_link.h:

src/drivers/thinkpad_audio.h:

src/drivers/thinkpad_ec_protocol.h:

src/drivers/thinkpad_hotkey_profile.h:

src/drivers/thinkpad_smi.h:

src/drivers/acpi_mode.h:

src/drivers/audio_hotkeys.h:

src/drivers/fn_probe.h:

src/drivers/fn_trace.h:

src/drivers/audio_volume.h:

src/drivers/hda_pcm_ring.h:

src/drivers/pcm_mixer.h:

src/drivers/hda_pcm.h:

src/core/firmware_diag.h:

src/drivers/power_diag.h:

src/fs/file_operations.h:

src/gui/game_input.h:

src/core/user_arena.h:

src/fs/ramfs.h:

src/fs/file_time.h:

src/fs/../arch/rtc.h:

src/fs/recovery.h:

src/arch/boot_module.h:

src/arch/../../limine.h:

src/fs/ext4_vfs.h:

third_party/lwext4/include/ext4.h:

third_party/lwext4/include/ext4_config.h:

third_party/lwext4/include/ext4_types.h:

third_party/lwext4/include/ext4_blockdev.h:

third_party/lwext4/include/ext4_bcache.h:

third_party/lwext4/include/misc/tree.h:

third_party/lwext4/include/misc/../ext4_config.h:

third_party/lwext4/include/misc/queue.h:

third_party/lwext4/include/ext4_errno.h:

third_party/lwext4/include/ext4_oflags.h:

third_party/lwext4/include/ext4_debug.h:

src/fs/ext4_libc/inttypes.h:

src/fs/usb_autogrow.h:

src/fs/storage_policy.h:

third_party/lwext4/include/ext4_mkfs.h:

third_party/lwext4/include/ext4_fs.h:

third_party/lwext4/include/ext4_misc.h:

src/fs/fat32_vfs.h:

src/fs/fat_time.h:

third_party/fatfs/ff.h:

third_party/fatfs/ffconf.h:

third_party/fatfs/diskio.h:

src/fs/tar.h:

src/core/exec.h:

src/core/../drivers/gpu_launch_trace.h:

src/core/elf.h:

src/core/wiz.h:

src/core/frame_gap_trace.h:

src/drivers/intel_gpu.h:

src/drivers/gpu_cmds.h:

src/drivers/gpu_scene_commands.h:

src/drivers/gpu_address_space.h:

src/drivers/gpu_mapping_cache.h:

src/drivers/gpu_display.h:

src/drivers/gpu_cursor.h:

src/drivers/../gui/cursor_shape.h:

src/drivers/gpu_avc_probe.h:

src/drivers/../core/avc.h:

src/drivers/gpu_video_surfaces.h:

src/drivers/gpu_kbl_clock.h:

src/drivers/gpu_vcs_test.h:

src/drivers/gpu_avc_runtime.h:

src/drivers/intel_render.h:

src/drivers/gpu_render_commands.h:

src/drivers/gpu_gen9_pipeline.h:

src/drivers/gen9_glass_shader.h:

src/drivers/gen9_video_shader.h:

src/drivers/gpu_render_reset.h:

src/drivers/gpu_gen9_workarounds.h:

src/drivers/gpu_upload_cache.h:

src/drivers/gpu_upload_storage.h:

src/drivers/gpu_alpha_coverage.h:

src/drivers/gpu_alpha_tail_wait.h:

src/drivers/gpu_video_present.h:

src/drivers/../core/video_present.h:

src/arch/apic_timer.h:

src/core/smp_foundation_test.h:

src/drivers/power_diag_collect.h:

src/drivers/battery_acpi.h:

third_party/uacpi/include/uacpi/uacpi.h:

third_party/uacpi/include/uacpi/types.h:

third_party/uacpi/include/uacpi/status.h:

third_party/uacpi/include/uacpi/internal/compiler.h:

third_party/uacpi/include/uacpi/platform/compiler.h:

third_party/uacpi/include/uacpi/platform/types.h:

third_party/uacpi/include/uacpi/helpers.h:

third_party/uacpi/include/uacpi/platform/arch_helpers.h:

third_party/uacpi/include/uacpi/platform/atomic.h:

third_party/uacpi/include/uacpi/platform/config.h:

third_party/uacpi/include/uacpi/log.h:

third_party/uacpi/include/uacpi/kernel_api.h:

third_party/uacpi/include/uacpi/namespace.h:

third_party/uacpi/include/uacpi/utilities.h:

third_party/uacpi/include/uacpi/resources.h:

third_party/uacpi/include/uacpi/opregion.h:

third_party/uacpi/include/uacpi/context.h:

src/drivers/battery.h:

src/drivers/battery_ec_wait.h:

src/gui/boot_splash.h:

src/drivers/synaptics.h:

src/drivers/scroll_accumulator.h:

src/drivers/ps2kb.h:
