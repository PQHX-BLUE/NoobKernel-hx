/* 用户空间内存访问工具：copyin / copyout / copyinstr / fetch_* / store_*
 *
 * 在用户页表的虚拟地址和内核缓冲区之间安全地拷贝数据
 * 使用 walkaddr 逐页翻译虚拟地址，处理跨页边界的情况
 * 出错时返回 -EFAULT（无效地址），不回滚已拷贝的部分
 *
 * copyin:   从用户空间拷贝数据到内核
 * copyout:  从内核拷贝数据到用户空间
 * copyinstr:从用户空间拷贝以 '\0' 结尾的字符串到内核
 *           至多拷贝 max 字节，超长返回 -ENAMETOOLONG
 *
 * fetch_data: 从 trapframe arg_n 取用户指针 → 校验 → copyin
 * fetch_str:  从 trapframe arg_n 取用户字符串指针 → 校验 → copyinstr
 * store_data: 从 trapframe arg_n 取用户指针 → 校验 → copyout
 */
#include <syscall/syscall.h>
#include <mm/pagetable.h>
#include <mm/vm.h>
#include <misc/string.h>
#include <misc/errno.h>

static inline int user_range_ok(uintptr_t uaddr, size_t len)
{
	if (uaddr < USER_BASE)
		return 0;
	if (uaddr >= USER_TOP)
		return 0;
	if (uaddr + len < uaddr)
		return 0;
	if (uaddr + len > USER_TOP)
		return 0;
	return 1;
}

int fetch_data(void *dst, int arg_n, size_t len)
{
	uintptr_t uaddr = arg_ptr(arg_n);
	if (!user_range_ok(uaddr, len))
		return -EFAULT;
	return copyin(thiscpu()->proc->pagetable, dst, uaddr, len);
}

int fetch_str(char *dst, int arg_n, size_t max)
{
	uintptr_t uaddr = arg_ptr(arg_n);
	if (!user_range_ok(uaddr, 1))
		return -EFAULT;
	return copyinstr(thiscpu()->proc->pagetable, dst, uaddr, max);
}

int store_data(int arg_n, const void *src, size_t len)
{
	uintptr_t uaddr = arg_ptr(arg_n);
	if (!user_range_ok(uaddr, len))
		return -EFAULT;
	return copyout(thiscpu()->proc->pagetable, uaddr, src, len);
}

int copyin(pagetable_t pagetable, void *dst, uintptr_t srcva, size_t len)
{
	while (len > 0) {
		uintptr_t pa = walkaddr(pagetable, srcva);
		if (pa == 0) {
			return -EFAULT;
		}
		size_t off = srcva & (PAGE_SIZE - 1);
		size_t n = PAGE_SIZE - off;
		if (n > len)
			n = len;
		memcpy(dst, (const void *)(pa + off), n);
		dst += n;
		srcva += n;
		len -= n;
	}
	return 0;
}

int copyout(pagetable_t pagetable, uintptr_t dstva, const void *src,
	    size_t len)
{
	while (len > 0) {
		uintptr_t pa = walkaddr(pagetable, dstva);
		if (pa == 0)
			return -EFAULT;
		size_t off = dstva & (PAGE_SIZE - 1);
		size_t n = PAGE_SIZE - off;
		if (n > len)
			n = len;
		memcpy((void *)(pa + off), src, n);
		src += n;
		dstva += n;
		len -= n;
	}
	return 0;
}

int copyinstr(pagetable_t pagetable, char *dst, uintptr_t srcva, size_t max)
{
	size_t copied = 0;
	while (copied < max) {
		uintptr_t pa = walkaddr(pagetable, srcva);
		if (pa == 0)
			return -EFAULT;
		size_t off = srcva & (PAGE_SIZE - 1);
		while (off < PAGE_SIZE && copied < max) {
			char c = *(char *)(pa + off);
			dst[copied] = c;
			copied++;
			off++;
			srcva++;
			if (c == 0)
				return 0;
		}
	}
	dst[max - 1] = 0;
	return -ENAMETOOLONG;
}
