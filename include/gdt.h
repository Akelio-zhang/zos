#ifndef INCLUDE_GDT_H_
#define INCLUDE_GDT_H_

/* Selectors encode the table index in bits 3 and up, with TI=RPL=0. */
#define KERNEL_CS (1U << 3)
#define KERNEL_DS (2U << 3)

void gdt_init(void);

#endif
