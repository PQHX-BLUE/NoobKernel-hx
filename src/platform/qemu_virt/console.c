#include <hal/console.h>
#include <hal/sbi.h>

void console_putchar(int ch)
{
	sbi_console_putchar(ch);
}

int console_getchar(void)
{
	return sbi_console_getchar();
}

void console_shutdown(void)
{
	sbi_shutdown();
}
