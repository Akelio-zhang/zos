section .rodata align=4

%macro embed 2
    align 4
    global %1_elf_start, %1_elf_end
%1_elf_start:
    incbin %strcat(USER_DIR, %2)
%1_elf_end:
%endmacro

embed echo, "echo.elf"
embed counter, "counter.elf"
embed fault, "fault.elf"
