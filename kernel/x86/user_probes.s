bits 32
section .rodata
global user_probe, user_probe_end, user_fault_probe, user_fault_probe_end
global user_isolation_probe, user_isolation_probe_end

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

; Both test address spaces map this code at USER_BASE and private data
; at USER_BASE + PAGE_SIZE. Return the old value and modify only our page.
user_isolation_probe:
    mov ebx, [0x40001000]
    inc dword [0x40001000]
    mov eax, 2              ; SYS_EXIT
    int 0x80
    ud2
user_isolation_probe_end:

; Data page: private tag, counter, stop command. Keep the tag live in
; both EDI and the user stack across arbitrary timer interrupts.
global user_spin, user_spin_end
user_spin:
    mov esi, 0x40001000
    mov edi, [esi]
    push edi
.loop:
    cmp edi, [esi]
    jne .bad
    cmp edi, [esp]
    jne .bad
    inc dword [esi + 4]
    mov eax, [esi + 8]
    test eax, eax
    jz .loop
    cmp eax, 1
    jne .exit
    mov eax, [0xb8000]      ; A: deliberate supervisor-page fault
.bad:
    ud2
.exit:
    pop ebx                 ; B: return its private tag
    mov eax, 2
    int 0x80
    ud2
user_spin_end:
