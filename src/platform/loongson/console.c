#include <arch/cpu.h>
#include <hal/console.h>

void console_putchar(int ch)
{
	(void)ch;
}

int console_getchar(void)
{
	return -1;
}

void console_shutdown(void)
{
	for (;;)
		arch_wait_for_interrupt();
}
