section .rodata align=4
global echo_elf_start, echo_elf_end
echo_elf_start:
    incbin USER_ELF_PATH
echo_elf_end:
