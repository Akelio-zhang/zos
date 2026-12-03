bits 32
section .text
global gdt_load

gdt_load:
    mov eax, [esp + 4]
    mov ecx, [esp + 8]
    mov edx, [esp + 12]
    lgdt [eax]

    ; A far return reloads the hidden descriptor cache for CS.
    push ecx
    push dword .reload_data
    retf

.reload_data:
    mov ds, dx
    mov es, dx
    mov fs, dx
    mov gs, dx
    mov ss, dx
    ret
