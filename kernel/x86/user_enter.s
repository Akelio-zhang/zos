bits 32
section .text
global user_enter, user_leave

user_enter:
    mov eax, [esp + 4]
    mov edx, [esp + 8]
    push ebp
    push ebx
    push esi
    push edi
    mov [saved_kernel_sp], esp

    ; IRET to a lower privilege pops EIP, CS, EFLAGS, ESP, SS.
    push dword 0x23           ; USER_DS
    push edx
    push dword 0x202          ; IF set, IOPL 0
    push dword 0x1b           ; USER_CS
    push eax
    mov ax, 0x23
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    iretd

user_leave:
    ; Called from the interrupt gate, with kernel segments and IRQs off.
    mov eax, [esp + 4]
    mov esp, [saved_kernel_sp]
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

section .bss align=4
saved_kernel_sp: resd 1
