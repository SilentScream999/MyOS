.section .rodata.iwl8265_firmware,"a",@progbits
.balign 16
.global wyzar_iwl8265_firmware_start
.global wyzar_iwl8265_firmware_end
wyzar_iwl8265_firmware_start:
.incbin "third_party/iwl8265/iwlwifi-8265-36.ucode"
wyzar_iwl8265_firmware_end:
.section .note.GNU-stack,"",@progbits
