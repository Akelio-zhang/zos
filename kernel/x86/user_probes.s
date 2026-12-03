bits 32
section .rodata
global user_probe, user_probe_end, user_fault_probe, user_fault_probe_end

user_probe:
    ; Ring 0 must reject an unmapped/kernel pointer instead of reading it.
    mov eax, 1
    mov ebx, 1
    mov ecx, 0xb8000
    mov edx, 1
    int 0x80
    cmp eax, -1
    jne .failed

    call .position
.position:
    pop ecx
    add ecx, .message - .position
    mov eax, 1
    mov ebx, 1
    mov edx, .endmsg - .message
    int 0x80
    cmp eax, .endmsg - .message
    jne .failed
    xor ebx, ebx
    jmp .exit
.failed:
    mov ebx, 1
.exit:
    mov eax, 2
    int 0x80
    ud2
.message: db "Ring 3: syscall write", 10
.endmsg:
user_probe_end:

user_fault_probe:
    mov eax, [0xb8000]       ; Present, supervisor-only VGA page.
    ud2
user_fault_probe_end:
