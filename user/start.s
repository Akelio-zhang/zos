bits 32
section .text
global _start
extern user_main

; The initial user stack is [argc, argv[0], ..., argv[argc-1], NULL].
_start:
    mov eax, [esp]
    lea ecx, [esp + 4]
    sub esp, 8
    push ecx
    push eax
    call user_main
    mov ebx, eax
    mov eax, 2              ; SYS_EXIT
    int 0x80
    ud2
