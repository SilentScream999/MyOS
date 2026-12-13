/* The firmware enters the 32-bit FACS waking vector in real mode. Copy this
 * blob to a paragraph-aligned page below 1 MiB and patch the labeled fields. */
.section .rodata,"a"
.balign 16
.global s3_wake_start, s3_wake_end
.global s3_wake_segment, s3_wake_gdt_base, s3_wake_gdt
.global s3_wake_reset_check
.global s3_wake_off_port, s3_wake_off_request
.global s3_wake_protected, s3_wake_protected_target
.global s3_wake_long, s3_wake_long_target
.global s3_wake_base, s3_wake_root, s3_wake_efer, s3_wake_return

.code16
s3_wake_start:
    cli
    .byte 0xea                        /* far jump to our local real-mode CS */
    .word .Lreal - s3_wake_start
s3_wake_segment: .word 0
.Lreal:
    cld
    /* All early data lives in the normalized CS. Load kernel data segments
     * after the protected-mode jump, independent of firmware's cached DS. */
    movw %cs:(s3_wake_off_port - s3_wake_start), %dx
    testw %dx, %dx
    jz .Lcheck_reset
    /* Pre-mount wake diagnostic. Firmware supplied both PM1a and _S5. */
    movw %cs:(s3_wake_off_request - s3_wake_start), %ax
    outw %ax, %dx
    orw $0x2000, %ax
    outw %ax, %dx
.Lcheck_reset:
    cmpb $0, %cs:(s3_wake_reset_check - s3_wake_start)
    je .Lcontinue
    /* Opt-in diagnostic: signal firmware handoff before enabling paging. */
    movw $0xcf9, %dx
    movb $0x02, %al
    outb %al, %dx
    movb $0x06, %al
    outb %al, %dx
.Lcontinue:
    lgdtl %cs:(s3_wake_gdtr - s3_wake_start)
    movl %cr0, %eax
    orl $1, %eax
    movl %eax, %cr0
    .byte 0x66, 0xea
s3_wake_protected_target: .long 0
    .word 0x18

.code32
s3_wake_protected:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    .byte 0xbb                        /* mov imm32, %ebx */
s3_wake_base: .long 0
    movl $(1 << 5), %eax              /* PAE, four-level bootstrap tables */
    movl %eax, %cr4
    movl (s3_wake_root - s3_wake_start)(%ebx), %eax
    movl %eax, %cr3
    movl $0xc0000080, %ecx
    movl (s3_wake_efer - s3_wake_start)(%ebx), %eax
    xorl %edx, %edx
    wrmsr
    movl %cr0, %eax
    orl $(1 << 31), %eax
    movl %eax, %cr0
    .byte 0xea
s3_wake_long_target: .long 0
    .word 0x08

.code64
s3_wake_long:
    movq (s3_wake_cpu - s3_wake_start)(%rbx), %rdi
    testq %rdi, %rdi
    jz .Lbsp_return
    movq (%rdi), %rsp
    xorq %rbp, %rbp
    call *(s3_wake_return - s3_wake_start)(%rbx)
    ud2
.Lbsp_return:
    jmp *(s3_wake_return - s3_wake_start)(%rbx)

.balign 8, 0
s3_wake_gdt:
    .quad 0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0x00cf9a000000ffff
s3_wake_gdtr: .word 31
s3_wake_gdt_base: .long 0
s3_wake_root: .long 0
s3_wake_efer: .long 0
s3_wake_return: .quad 0
.global s3_wake_cpu
s3_wake_cpu: .quad 0
s3_wake_reset_check: .byte 0
s3_wake_off_port: .word 0
s3_wake_off_request: .word 0
s3_wake_end:

/* Save BSP state with IRQs masked. Controller restoration is done in C++. */
.macro checkpoint_msr number, slot
    movl $\number, %ecx
    rdmsr
    movl %eax, \slot(%rip)
    movl %edx, \slot+4(%rip)
.endm
.macro recover_msr number, slot
    movl $\number, %ecx
    movl \slot(%rip), %eax
    movl \slot+4(%rip), %edx
    wrmsr
.endm
.text
.global s3_probe_enter, s3_probe_resume
s3_probe_enter:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, saved_rsp(%rip)
    movq %cr3, %rax
    movq %rax, saved_cr3(%rip)
    movq %cr0, %rax
    movq %rax, saved_cr0(%rip)
    movq %cr4, %rax
    movq %rax, saved_cr4(%rip)
    sgdt saved_gdt(%rip)
    sidt saved_idt(%rip)
    str saved_tr(%rip)
    fxsave64 saved_fx(%rip)
    checkpoint_msr 0x277, saved_pat
    checkpoint_msr 0xc0000081, saved_star
    checkpoint_msr 0xc0000082, saved_lstar
    checkpoint_msr 0xc0000084, saved_sfmask
    checkpoint_msr 0xc0000100, saved_fs_base
    checkpoint_msr 0xc0000101, saved_gs_base
    checkpoint_msr 0xc0000102, saved_kernel_gs_base
    movw %di, %dx
    movw %si, %ax
    wbinvd
    outw %ax, %dx
.Lwait:
    hlt
    jmp .Lwait

s3_probe_resume:
    movq saved_cr4(%rip), %rax
    movq %rax, %cr4
    recover_msr 0x277, saved_pat
    movq saved_cr0(%rip), %rax
    movq %rax, %cr0
    movq saved_cr3(%rip), %rax
    movq %rax, %cr3
    lgdt saved_gdt(%rip)
    lidt saved_idt(%rip)
    movzwq saved_tr(%rip), %rax
    movq saved_gdt+2(%rip), %rcx
    /* LTR requires an available TSS. Hardware marks it busy again. */
    andb $0xfd, 5(%rcx,%rax)
    ltr %ax
    recover_msr 0xc0000081, saved_star
    recover_msr 0xc0000082, saved_lstar
    recover_msr 0xc0000084, saved_sfmask
    recover_msr 0xc0000100, saved_fs_base
    recover_msr 0xc0000101, saved_gs_base
    recover_msr 0xc0000102, saved_kernel_gs_base
    fxrstor64 saved_fx(%rip)
    movq saved_rsp(%rip), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    movl $1, %eax
    ret

.bss
.balign 8
saved_rsp: .zero 8
saved_cr3: .zero 8
saved_cr0: .zero 8
saved_cr4: .zero 8
saved_pat: .zero 8
saved_star: .zero 8
saved_lstar: .zero 8
saved_sfmask: .zero 8
saved_fs_base: .zero 8
saved_gs_base: .zero 8
saved_kernel_gs_base: .zero 8
saved_gdt: .zero 10
saved_idt: .zero 10
saved_tr: .zero 2
.balign 16
saved_fx: .zero 512

.section .note.GNU-stack,"",@progbits
