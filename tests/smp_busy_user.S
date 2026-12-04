.global _start
.section .text
_start:
    # Intentionally never enter the kernel: compositor progress must come from
    # its pinned CPU while this application consumes the BSP in ring 3.
1:
    pause
    jmp 1b
.section .note.GNU-stack,"",@progbits
