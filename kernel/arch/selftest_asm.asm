bits 64
default rel

extern arch_test_unexpected_return
global arch_test_ud, arch_test_gp, arch_test_pf
global arch_test_ud_fault, arch_test_gp_fault, arch_test_pf_fault
global arch_test_df_stack, arch_test_df_stack_fault

section .text

; UD/GP/PF entries never return. RDI retains the trigger argument; RSP stays valid.
; Known GPR values make the saved context visible without an ISR return test.
%macro prepare_registers 0
    mov rax, 0x1111111111111111
    mov rbx, 0x2222222222222222
    mov rcx, 0x3333333333333333
    mov rdx, 0x4444444444444444
    mov rsi, 0x5555555555555555
    mov rbp, 0x7777777777777777
    mov r8,  0x8888888888888888
    mov r9,  0x9999999999999999
    mov r10, 0xAAAAAAAAAAAAAAAA
    mov r11, 0xBBBBBBBBBBBBBBBB
    mov r12, 0xCCCCCCCCCCCCCCCC
    mov r13, 0xDDDDDDDDDDDDDDDD
    mov r14, 0xEEEEEEEEEEEEEEEE
    mov r15, 0xFFFFFFFFFFFFFFFF
%endmacro

arch_test_ud:
    prepare_registers
    mov rdi, 0x6666666666666666
arch_test_ud_fault:
    ud2
    jmp arch_test_unexpected_return

arch_test_gp:
    prepare_registers
    mov ax, di
arch_test_gp_fault:
    mov ds, ax
    jmp arch_test_unexpected_return

arch_test_pf:
    prepare_registers
arch_test_pf_fault:
    mov rax, [rdi]
    jmp arch_test_unexpected_return

; Unlike UD/GP/PF, this test abandons the normal stack to fault during #PF delivery.
arch_test_df_stack:
    mov rbx, rsp
    mov rsp, rdi
arch_test_df_stack_fault:
    push rax
    mov rsp, rbx                ; unexpected success: restore a valid C-entry stack
    jmp arch_test_unexpected_return

; Exercise all 64 bits, with a distinct value per register. CMP can encode
; these negative immediates directly, so the checks need no scratch register.
%macro irq_registers 16
    %xdefine %%operation %1
    %assign %%sentinel -101
    %rep 15
        %rotate 1
        %%operation %1, %%sentinel
        %ifidni %%operation, cmp
            jne .failed
        %endif
        %assign %%sentinel %%sentinel - 1
    %endrep
%endmacro

global arch_test_irq_wakeup
arch_test_irq_wakeup:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov [irq_saved_rsp], rsp
    irq_registers mov, rax, rbx, rcx, rdx, rsi, rdi, rbp, r8, r9, r10, r11, r12, r13, r14, r15
    sti                         ; also accept a pending IRQ when called with IF clear
    hlt
    cmp rsp, [irq_saved_rsp]
    jne .failed
    irq_registers cmp, rax, rbx, rcx, rdx, rsi, rdi, rbp, r8, r9, r10, r11, r12, r13, r14, r15
    mov eax, 1
    jmp .restore
.failed:
    mov rsp, [irq_saved_rsp]
    xor eax, eax
.restore:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

section .bss
align 8
irq_saved_rsp: resq 1

section .note.GNU-stack noalloc noexec nowrite progbits
