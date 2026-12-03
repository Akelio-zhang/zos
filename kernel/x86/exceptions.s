bits 32
section .text
extern trap_dispatch

%macro exception_stub 1
exception_%1:
    ; These vectors already have a CPU-pushed error code.
    %if %1 != 8 && (%1 < 10 || %1 > 14) && %1 != 17 && %1 != 21 && %1 != 29 && %1 != 30
        push dword 0
    %endif
    push dword %1
    jmp trap_common
%endmacro

%assign vector 0
%rep 32
    exception_stub vector
    %assign vector vector + 1
%endrep

%assign irq 0
%rep 16
irq_%+irq:
    push dword 0
    push dword (32 + irq)
    jmp trap_common
    %assign irq irq + 1
%endrep

global syscall_stub
syscall_stub:
    push dword 0
    push dword 0x80
    jmp trap_common

trap_common:
    pushad
    xor eax, eax
    mov ax, ds
    push eax
    mov ax, es
    push eax
    mov ax, fs
    push eax
    mov ax, gs
    push eax
    mov ax, 0x10              ; KERNEL_DS from gdt.h
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ebx, esp               ; EBX is callee-saved in the C ABI.
    cld
    and esp, -16
    sub esp, 12
    push ebx
    call trap_dispatch
    mov esp, ebx
    pop eax
    mov gs, ax
    pop eax
    mov fs, ax
    pop eax
    mov es, ax
    pop eax
    mov ds, ax
    popad
    add esp, 8                 ; Drop the vector and normalized error code.
    iretd

section .rodata align=4
global exception_stubs
exception_stubs:
%assign vector 0
%rep 32
    dd exception_%+vector
    %assign vector vector + 1
%endrep


global irq_stubs
irq_stubs:
%assign irq 0
%rep 16
    dd irq_%+irq
    %assign irq irq + 1
%endrep
