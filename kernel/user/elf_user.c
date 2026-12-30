#include "elf_user.h"
#include "string.h"
#include "user.h"
#include "vmm.h"

#define PT_LOAD 1U
#define PF_X 1U
#define PF_W 2U
#define STACK_BASE (USER_LIMIT - PAGE_SIZE)
#define IMAGE_LIMIT (STACK_BASE - PAGE_SIZE)  /* Leave an unmapped guard page. */
#define MAX_ARGS 16

struct elf_header {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};

struct program_header {
    uint32_t type, offset, va, pa, filesz, memsz, flags, align;
};

static int valid_header(const struct elf_header *h, uint32_t size)
{
    return size >= sizeof(*h) &&
           h->ident[0] == 0x7F && h->ident[1] == 'E' &&
           h->ident[2] == 'L' && h->ident[3] == 'F' &&
           h->ident[4] == 1 && h->ident[5] == 1 && h->ident[6] == 1 &&
           h->type == 2 && h->machine == 3 && h->version == 1 &&
           h->ehsize == sizeof(*h) && h->phentsize == sizeof(struct program_header) &&
           h->phoff <= size && h->phnum <= (size - h->phoff) / h->phentsize;
}

static int load_segment(struct address_space *space,
                        const struct program_header *p, const uint8_t *image,
                        uint32_t size)
{
    uint32_t offset;
    if (p->va < USER_BASE || p->va >= IMAGE_LIMIT ||
        (p->va & (PAGE_SIZE - 1)) || (p->offset & (PAGE_SIZE - 1)) ||
        p->memsz > IMAGE_LIMIT - p->va || p->filesz > p->memsz ||
        p->offset > size || p->filesz > size - p->offset ||
        (p->flags & (PF_W | PF_X)) == (PF_W | PF_X))
        return -1;

    for (offset = 0; offset < p->memsz; offset += PAGE_SIZE) {
        uint32_t copy = offset < p->filesz ? p->filesz - offset : 0;
        uint32_t phys = address_space_map_user(space, p->va + offset, p->flags & PF_W);

        if (!phys)
            return -1;
        if (copy > PAGE_SIZE)
            copy = PAGE_SIZE;
        if (copy)
            memcpy((uint8_t *)phys, image + p->offset + offset, copy);
    } /* Allocated frames are already zeroed, including BSS. */
    return 0;
}

static uint32_t build_stack(struct address_space *space, int argc,
                            const char *const argv[])
{
    uint32_t phys, sp = PAGE_SIZE, args[MAX_ARGS], *words;
    int i;

    if (!argv || argc < 1 || argc > MAX_ARGS)
        return 0;
    phys = address_space_map_user(space, STACK_BASE, 1);
    if (!phys)
        return 0;
    for (i = argc - 1; i >= 0; i--) {
        uint32_t len;
        if (!argv[i])
            return 0;
        len = strlen(argv[i]) + 1;
        if (len > sp)
            return 0;
        sp -= len;
        memcpy((uint8_t *)phys + sp, (const uint8_t *)argv[i], len);
        args[i] = STACK_BASE + sp;
    }
    if (sp < (argc + 2) * sizeof(*words) + 64)
        return 0;
    sp = (sp - (argc + 2) * sizeof(*words)) & ~15U;
    words = (uint32_t *)(phys + sp);
    words[0] = argc;
    for (i = 0; i < argc; i++)
        words[i + 1] = args[i];
    words[argc + 1] = 0;
    return STACK_BASE + sp;
}

int elf_load(struct address_space *space, struct elf_entry *entry,
             const uint8_t *image, uint32_t size, int argc, const char *const argv[])
{
    const struct elf_header *header = (const struct elf_header *)image;
    uint32_t i, sp;
    int executable_entry = 0;

    if (!image || !valid_header(header, size) || address_space_create(space) < 0)
        return -1;
    for (i = 0; i < header->phnum; i++) {
        const struct program_header *p = (const struct program_header *)
            (image + header->phoff + i * header->phentsize);
        if (p->type != PT_LOAD)
            continue;
        if (!p->memsz && !p->filesz)
            continue;
        if (load_segment(space, p, image, size) < 0)
            goto fail;
        if ((p->flags & PF_X) && header->entry >= p->va &&
            header->entry - p->va < p->filesz)
            executable_entry = 1;
    }
    if (!executable_entry)
        goto fail;
    sp = build_stack(space, argc, argv);
    if (!sp)
        goto fail;
    entry->pc = header->entry;
    entry->sp = sp;
    return 0;
fail:
    address_space_destroy(space);
    return -1;
}

int elf_run(const uint8_t *image, uint32_t size, int argc, const char *const argv[])
{
    struct address_space space = {0};
    struct elf_entry entry;
    int status;

    if (elf_load(&space, &entry, image, size, argc, argv) < 0)
        return -1;
    address_space_activate(&space);
    status = user_enter(entry.pc, entry.sp);
    address_space_activate(NULL);
    address_space_destroy(&space);
    return status;
}
