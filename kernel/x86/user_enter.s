bits 32
section .text
global user_enter, user_leave

extern gdt_set_esp0, gdt_get_esp0

user_enter:
    push ebp
    push ebx
    push esi
    push edi
    ; Keep the caller above ESP0. Ring-3 traps grow down below it.
    mov eax, esp
    sub esp, 8
    push eax
    call gdt_set_esp0
    add esp, 12
    mov eax, [esp + 20]
    mov edx, [esp + 24]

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
    mov ebx, [esp + 4]
    sub esp, 12
    call gdt_get_esp0
    mov esp, eax
    mov eax, ebx
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
