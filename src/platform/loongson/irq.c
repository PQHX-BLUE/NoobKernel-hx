#include <misc/stddef.h>
#include <misc/log.h>

void plic_init(void)
{
	panic("loongson irq controller is not implemented");
}

void plic_set_priority(u32 irqno, u32 priority)
{
	(void)irqno;
	(void)priority;
	panic("loongson irq priority is not implemented");
}

void plic_enable(char mode, u64 hartid, u32 irqno)
{
	(void)mode;
	(void)hartid;
	(void)irqno;
	panic("loongson irq enable is not implemented");
}

void plic_disable(char mode, u64 hartid, u32 irqno)
{
	(void)mode;
	(void)hartid;
	(void)irqno;
	panic("loongson irq disable is not implemented");
}

void plic_set_threshold(char mode, u64 hartid, u32 threshold)
{
	(void)mode;
	(void)hartid;
	(void)threshold;
	panic("loongson irq threshold is not implemented");
}

u32 plic_claim(char mode, u64 hartid)
{
	(void)mode;
	(void)hartid;
	panic("loongson irq claim is not implemented");
}

void plic_complete(char mode, u64 hartid, u32 irqno)
{
	(void)mode;
	(void)hartid;
	(void)irqno;
	panic("loongson irq complete is not implemented");
}
