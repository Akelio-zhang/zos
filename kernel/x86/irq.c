#include "irq.h"
#include "common.h"
#include "thread.h"
#include "debug.h"

#define PIC1 0x20
#define PIC2 0xA0
#define PIC_EOI 0x20
#define PIT_INPUT_HZ 1193182U

static volatile uint32_t ticks;

static void pic_write(uint16_t port, uint8_t byte)
{
    outb(port, byte);
    outb(0x80, 0); /* Allow the legacy PIC time between ICWs. */
}

void pic_init(void)
{
    pic_write(PIC1, 0x11);
    pic_write(PIC2, 0x11);
    pic_write(PIC1 + 1, IRQ_BASE);
    pic_write(PIC2 + 1, IRQ_BASE + 8);
    pic_write(PIC1 + 1, 1 << 2); /* Slave is wired to master IRQ2. */
    pic_write(PIC2 + 1, 2);
    pic_write(PIC1 + 1, 0x01);
    pic_write(PIC2 + 1, 0x01);
    pic_write(PIC1 + 1, 0xFF);
    pic_write(PIC2 + 1, 0xFF);
}

void pit_init(void)
{
    const uint16_t divisor = (PIT_INPUT_HZ + PIT_HZ / 2) / PIT_HZ;

    outb(0x43, 0x34); /* Channel 0, low then high byte, rate generator. */
    outb(0x40, divisor & 0xFF);
    outb(0x40, divisor >> 8);
    outb(PIC1 + 1, 0xFE); /* Only IRQ0 is enabled in this kernel. */
}

uint32_t pit_ticks(void)
{
    return ticks;
}

void irq_dispatch(unsigned int irq, int from_user)
{
    assert(irq_disabled(), "IRQ gate left interrupts enabled");
    if (irq == 7 || irq == 15) {
        const uint16_t port = irq == 7 ? PIC1 : PIC2;
        outb(port, 0x0B); /* Read the in-service register. */
        if (!(inb(port) & 0x80)) {
            if (irq == 15)
                outb(PIC1, PIC_EOI);
            return;
        }
    }

    if (irq == 0) {
#ifdef ZOS_TEST_PRESSURE
        outb(PIC1, 0x0B); /* Select the in-service register. */
        assert(inb(PIC1) & 1U, "PIT interrupt not in service");
#endif
        ++ticks;
    }
    if (irq >= 8)
        outb(PIC2, PIC_EOI);
    outb(PIC1, PIC_EOI);
    /* Acknowledge before switching stacks: this IRQ frame may return later. */
    if (irq == 0) {
#ifdef ZOS_TEST_PRESSURE
        outb(PIC1, 0x0B); /* IRQ0 must no longer be in service. */
        assert(!(inb(PIC1) & 1U), "PIT scheduling before PIC acknowledgement");
#endif
        threads_on_tick(from_user);
    }
}
