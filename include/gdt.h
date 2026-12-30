#ifndef INCLUDE_GDT_H_
#define INCLUDE_GDT_H_

/* Selectors encode the table index in bits 3 and up, with TI=RPL=0. */
#define KERNEL_CS (1U << 3)
#define KERNEL_DS (2U << 3)
#define USER_CS   ((3U << 3) | 3U)
#define USER_DS   ((4U << 3) | 3U)
#define TSS_SEL   (5U << 3)

void gdt_init(void);
void gdt_set_esp0(unsigned int sp);
unsigned int gdt_get_esp0(void);

#endif
