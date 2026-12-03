bits 32
section .text
global _start
extern echo_main

; The initial user stack is [argc, argv[0], ..., argv[argc-1], NULL].
_start:
    mov eax, [esp]
    lea ecx, [esp + 4]
    sub esp, 8
    push ecx
    push eax
    call echo_main
    ud2
