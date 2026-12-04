# Exercise real SYSCALL/SYSRET with GS selectors changed in userspace, DF set,
# and an unmapped user stack. SMP_SELF_TEST also injects vector 2 on both GS
# transition windows; the private NMI IST must keep entry off the user stack.
.global _start
.section .text
_start:
    mov %rsp,%r15
    fninit
    fld1
    fldpi
    ldmxcsr rounding(%rip)
    pcmpeqd %xmm0,%xmm0
    movdqa %xmm0,%xmm1
    movdqa %xmm0,%xmm2
    movdqa %xmm0,%xmm3
    movdqa %xmm0,%xmm4
    movdqa %xmm0,%xmm5
    movdqa %xmm0,%xmm6
    movdqa %xmm0,%xmm7
    movdqa %xmm0,%xmm8
    movdqa %xmm0,%xmm9
    movdqa %xmm0,%xmm10
    movdqa %xmm0,%xmm11
    movdqa %xmm0,%xmm12
    movdqa %xmm0,%xmm13
    movdqa %xmm0,%xmm14
    movdqa %xmm0,%xmm15
    fxsave64 expected(%rip)
    mov $39,%eax
    syscall
    mov %rax,%r14
    mov $4096,%r12d
1:
    mov $0x1b,%eax
    mov %ax,%gs
    xor %eax,%eax
    mov %ax,%gs
    std
    xor %rsp,%rsp
    mov $39,%eax
    syscall
    mov %r15,%rsp
    cmp %r14,%rax
    jne 3f
    pushfq
    pop %rax
    test $0x400,%eax
    jz 3f
    cld
    dec %r12d
    jnz 1b
    mov $1000000,%ecx
2:
    pause
    loop 2b
    fxsave64 observed(%rip)
    lea expected(%rip),%rsi
    lea observed(%rip),%rdi
    mov $512,%ecx
    repe cmpsb
    jne 3f
    mov $1,%eax
    mov $1,%edi
    lea passed(%rip),%rsi
    mov $passed_end-passed,%edx
    syscall
    xor %edi,%edi
    jmp 4f
3:
    cld
    mov %r15,%rsp
    mov $1,%edi
4:
    mov $60,%eax
    syscall
    ud2
.section .rodata
passed:
    .ascii "CPU-local user entry passed\n"
passed_end:
.balign 4
rounding:
    .long 0x5f80
.section .bss
.balign 16
expected:
    .skip 512
observed:
    .skip 512
.section .note.GNU-stack,"",@progbits
