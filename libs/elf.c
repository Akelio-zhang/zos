#include "elf.h"

#define SHT_SYMTAB 2
#define SHT_STRTAB 3
#define STT_FUNC 2

elf_t elf_from_multiboot(multiboot_t *mb)
{
    uint32_t i;
    elf_t elf = {0};
    const elf_section_header_t *sections;

    if (!mb || !(mb->flags & MULTIBOOT_INFO_ELF) ||
        !mb->addr || mb->size != sizeof(*sections))
        return elf;

    sections = (const elf_section_header_t *)mb->addr;
    for (i = 0; i < mb->num; i++) {
        const elf_section_header_t *sym = &sections[i];
        const elf_section_header_t *str;

        if (sym->type != SHT_SYMTAB || !sym->addr ||
            sym->entsize != sizeof(elf_symbol_t) || sym->link >= mb->num)
            continue;

        str = &sections[sym->link];
        if (str->type != SHT_STRTAB || !str->addr || !str->size)
            continue;

        elf.symtab = (elf_symbol_t *)sym->addr;
        elf.symtabsz = sym->size;
        elf.strtab = (const char *)str->addr;
        elf.strtabsz = str->size;
        break;
    }
    return elf;
}

const char *elf_lookup_symbol(uint32_t addr, elf_t *elf)
{
    uint32_t i;

    for (i = 0; i < elf->symtabsz / sizeof(elf_symbol_t); i++) {
        const elf_symbol_t *sym = &elf->symtab[i];
        uint32_t end;

        if (ELF32_ST_TYPE(sym->info) != STT_FUNC ||
            addr < sym->value || addr - sym->value >= sym->size)
            continue;

        for (end = sym->name; end < elf->strtabsz; end++) {
            if (elf->strtab[end] == '\0')
                return &elf->strtab[sym->name];
        }
    }
    return NULL;
}
