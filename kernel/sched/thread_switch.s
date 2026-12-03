bits 32
section .text
global thread_switch, thread_trampoline
extern thread_run

; Called with IRQs off. A suspended IRQ handler later resumes and irets.
thread_switch:
    mov eax, [esp + 4]
    mov edx, [esp + 8]
    push ebp
    push ebx
    push esi
    push edi
    mov [eax], esp
    mov esp, edx
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

thread_trampoline:
    call thread_run
    ud2
