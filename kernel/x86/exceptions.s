bits 32
section .text
extern exception_dispatch

%macro exception_stub 1
exception_%1:
    ; These vectors already have a CPU-pushed error code.
    %if %1 != 8 && (%1 < 10 || %1 > 14) && %1 != 17 && %1 != 21 && %1 != 29 && %1 != 30
        push dword 0
    %endif
    push dword %1
    jmp exception_common
%endmacro

%assign vector 0
%rep 32
    exception_stub vector
    %assign vector vector + 1
%endrep

exception_common:
    pushad
    mov ebx, esp               ; EBX is callee-saved in the C ABI.
    cld
    and esp, -16
    sub esp, 12
    push ebx
    call exception_dispatch
    mov esp, ebx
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
