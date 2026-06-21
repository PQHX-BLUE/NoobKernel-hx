#include <config.h>
#include <hal/plic.h>
#include <misc/log.h>

#define PLIC_MAX_IRQ_NUM 1024
#define PLIC_CTX(hart, mode) ((hart) * 2 + ((mode) == 'S' ? 1 : 0))

extern struct plic_raw __plic_raw;
static volatile u32 *plic_base;

#define PLIC_PRIORITY(irqno) (*(volatile u32 *)(plic_base + (irqno)))
#define PLIC_ENABLE(ctx, word)                                                 \
	(*(volatile u32 *)(plic_base + 0x800 + (ctx) * 0x20 + (word)))
#define PLIC_THRESHOLD(ctx)                                                    \
	(*(volatile u32 *)(plic_base + 0x80000 + (ctx) * 0x400))
#define PLIC_CLAIM(ctx) (*(volatile u32 *)(plic_base + 0x80001 + (ctx) * 0x400))

#define PLIC_ADDR 0x0c000000ULL

void plic_init()
{
	plic_base = (volatile u32 *)PLIC_ADDR;
}

void plic_set_priority(u32 irqno, u32 priority)
{
	assert(irqno > 0 && irqno < PLIC_MAX_IRQ_NUM);
	PLIC_PRIORITY(irqno) = priority;
}

void plic_enable(char mode, u64 hartid, u32 irqno)
{
	assert(mode == 'S' || mode == 'M');
	assert(hartid < CPU_NUM);
	assert(irqno > 0 && irqno < PLIC_MAX_IRQ_NUM);
	u32 ctx = PLIC_CTX(hartid, mode);
	PLIC_ENABLE(ctx, irqno / 32) |= (1 << (irqno % 32));
}

void plic_disable(char mode, u64 hartid, u32 irqno)
{
	assert(mode == 'S' || mode == 'M');
	assert(hartid < CPU_NUM);
	assert(irqno > 0 && irqno < PLIC_MAX_IRQ_NUM);
	u32 ctx = PLIC_CTX(hartid, mode);
	PLIC_ENABLE(ctx, irqno / 32) &= ~(1 << (irqno % 32));
}

void plic_set_threshold(char mode, u64 hartid, u32 threshold)
{
	assert(mode == 'S' || mode == 'M');
	assert(hartid < CPU_NUM);
	PLIC_THRESHOLD(PLIC_CTX(hartid, mode)) = threshold;
}

u32 plic_claim(char mode, u64 hartid)
{
	assert(mode == 'S' || mode == 'M');
	assert(hartid < CPU_NUM);
	return PLIC_CLAIM(PLIC_CTX(hartid, mode));
}

void plic_complete(char mode, u64 hartid, u32 irqno)
{
	assert(mode == 'S' || mode == 'M');
	assert(hartid < CPU_NUM);
	assert(irqno > 0 && irqno < PLIC_MAX_IRQ_NUM);
	PLIC_CLAIM(PLIC_CTX(hartid, mode)) = irqno;
}
