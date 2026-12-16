.section .rodata.wifi_service,"a",@progbits
.balign 16
.global wifi_service_image
wifi_service_image:
.incbin "build/wifi-service.elf"
.section .note.GNU-stack,"",@progbits
