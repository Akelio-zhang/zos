/*
 *      kernel.ld -- 针对 kernel 格式所写的链接脚本
 */

ENTRY(start)
SECTIONS
{
    /* 段起始位置 */

    . = 0x100000;
    .multiboot : { KEEP(*(.multiboot)) }
    .text :
    {
        *(.text .text.*)
        . = ALIGN(4096);
    }

    .data :
    {
        *(.data .data.*)
        *(.rodata .rodata.*)
        . = ALIGN(4096);
    }

    .bss :
    {
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4096);
    }

    kernel_end = .;

    /DISCARD/ : { *(.comment) *(.eh_frame) }
}

