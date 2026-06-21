#include <hal/virtio.h>
#include <mm/kalloc.h>
#include <mm/pm.h>
#include <mm/vm.h>
#include <misc/string.h>
#include <misc/log.h>
#include <sync/barrier.h>
#include <hal/riscv.h>

/* Compile-time verification of VirtIO struct layouts */
_Static_assert(sizeof(struct virtq_desc) == 16, "virtq_desc must be 16 bytes");
_Static_assert(sizeof(struct virtq_used_elem) == 8, "virtq_used_elem must be 8 bytes");

/*
 * Avail ring layout without VIRTIO_RING_F_EVENT_IDX:
 *   flags(2) + idx(2) + ring[num](2*num) = 2*(2+num)
 * We never negotiate EVENT_IDX, so no used_event field.
 */
#define AVAIL_RING_SIZE(num) (sizeof(u16) * (2 + (num)))
#define USED_RING_SIZE(num) (sizeof(u16) * 2 + sizeof(struct virtq_used_elem) * (num))

struct virtq *virtq_create(struct virtio_mmio_regs *regs, u16 queue_idx,
			   u16 num, void *ext_mem)
{
	size_t size = vring_size(num);
	size = ALIGN_UP(size, PAGE_SIZE);

	void *mem;
	if (ext_mem) {
		mem = ext_mem;
	} else {
		mem = kmalloc(size);
		if (!mem) {
			errorf("virtq_create: failed to allocate memory");
			return NULL;
		}
	}
	memset(mem, 0, size);

	struct virtq *vq = kmalloc(sizeof(struct virtq));
	if (!vq) {
		kfree(mem);
		errorf("virtq_create: failed to allocate virtq struct");
		return NULL;
	}

	vq->regs = regs;
	vq->queue_idx = queue_idx;
	vq->num = num;
	vq->num_free = num;
	vq->free_head = 0;
	vq->avail_idx = 0;
	vq->used_idx = 0;
	vq->ext_mem = (ext_mem != NULL);
	vq->lock = SPINLOCK_INITIALIZER("virtq");

	for (int i = 0; i < VIRTQ_SIZE; i++) {
		vq->data[i] = NULL;
	}

	vq->descs = (struct virtq_desc *)mem;

	size_t avail_offset = sizeof(struct virtq_desc) * num;
	vq->avail = (struct virtq_avail *)((uintptr_t)mem + avail_offset);

	size_t used_offset = avail_offset + AVAIL_RING_SIZE(num);
	used_offset = ALIGN_UP(used_offset, VRING_ALIGN);
	vq->used = (struct virtq_used *)((uintptr_t)mem + used_offset);

	for (int i = 0; i < num; i++) {
		vq->descs[i].addr = 0;
		vq->descs[i].len = 0;
		vq->descs[i].flags = VRING_DESC_F_NEXT;
		vq->descs[i].next = (i + 1) % num;
	}
	vq->descs[num - 1].flags = 0;
	vq->descs[num - 1].next = 0;

	vq->avail->flags = 0;
	vq->avail->idx = 0;
	vq->used->flags = 0;
	vq->used->idx = 0;

	uintptr_t pa_desc = va2pa(kpagetable, (uintptr_t)vq->descs);
	uintptr_t pa_avail = va2pa(kpagetable, (uintptr_t)vq->avail);
	uintptr_t pa_used = va2pa(kpagetable, (uintptr_t)vq->used);
	infof("virtq created: num=%d, ext_mem=%d", num, vq->ext_mem);
	infof("  descs:  VA=%p PA=0x%lx", vq->descs, pa_desc);
	infof("  avail:  VA=%p PA=0x%lx", vq->avail, pa_avail);
	infof("  used:   VA=%p PA=0x%lx", vq->used, pa_used);

	return vq;
}

void virtq_destroy(struct virtq *vq)
{
	if (!vq)
		return;

	if (!vq->ext_mem)
		kfree(vq->descs);
	kfree(vq);
}

static u16 virtq_alloc_desc(struct virtq *vq)
{
	if (vq->num_free == 0) {
		return -1;
	}

	u16 idx = vq->free_head;
	vq->free_head = vq->descs[idx].next;
	vq->num_free--;

	return idx;
}

static void virtq_free_desc(struct virtq *vq, u16 idx)
{
	vq->descs[idx].addr = 0;
	vq->descs[idx].len = 0;
	vq->descs[idx].flags = VRING_DESC_F_NEXT;
	vq->descs[idx].next = vq->free_head;
	vq->free_head = idx;
	vq->num_free++;
}

int virtq_add_buf(struct virtq *vq, struct virtq_buf *in_bufs, int n_in,
		  struct virtq_buf *out_bufs, int n_out, void *token)
{
	spinlock_acquire(&vq->lock);

	int total = n_in + n_out;
	if (total > vq->num_free) {
		spinlock_release(&vq->lock);
		return -1;
	}

	u16 head = virtq_alloc_desc(vq);
	u16 prev = head;
	vq->data[head] = token;

	for (int i = 0; i < n_in; i++) {
		uintptr_t pa = va2pa(kpagetable, (uintptr_t)in_bufs[i].addr);
		if (!pa)
			panic("virtq_add_buf: va2pa returned 0 for in_buf[%d]=%p",
			      i, in_bufs[i].addr);
		vq->descs[prev].addr = pa;
		vq->descs[prev].len = in_bufs[i].len;
		vq->descs[prev].flags = 0;

		if (i < n_in - 1 || n_out > 0) {
			u16 next = virtq_alloc_desc(vq);
			vq->descs[prev].next = next;
			vq->descs[prev].flags |= VRING_DESC_F_NEXT;
			prev = next;
		}
	}

	for (int i = 0; i < n_out; i++) {
		uintptr_t pa = va2pa(kpagetable, (uintptr_t)out_bufs[i].addr);
		if (!pa)
			panic("virtq_add_buf: va2pa returned 0 for out_buf[%d]=%p",
			      i, out_bufs[i].addr);
		vq->descs[prev].addr = pa;
		vq->descs[prev].len = out_bufs[i].len;
		vq->descs[prev].flags = VRING_DESC_F_WRITE;

		if (i < n_out - 1) {
			u16 next = virtq_alloc_desc(vq);
			vq->descs[prev].next = next;
			vq->descs[prev].flags |= VRING_DESC_F_NEXT;
			prev = next;
		}
	}

	vq->descs[prev].flags &= ~VRING_DESC_F_NEXT;
	vq->descs[prev].next = 0;

	u16 avail_idx = vq->avail_idx % vq->num;
	vq->avail->ring[avail_idx] = head;
	dma_wmb();
	vq->avail->idx = ++vq->avail_idx;

	spinlock_release(&vq->lock);

	return head;
}

void *virtq_get_buf(struct virtq *vq, u32 *len)
{
	spinlock_acquire(&vq->lock);

	dma_rmb();
	u16 used_idx = vq->used->idx;
	if (vq->used_idx == used_idx) {
		spinlock_release(&vq->lock);
		return NULL;
	}

	u16 idx = vq->used_idx % vq->num;
	u16 head = vq->used->ring[idx].id;
	if (len) {
		*len = vq->used->ring[idx].len;
	}

	void *token = vq->data[head];
	vq->data[head] = NULL;

	u16 next;
	while (vq->descs[head].flags & VRING_DESC_F_NEXT) {
		next = vq->descs[head].next;
		virtq_free_desc(vq, head);
		head = next;
	}
	virtq_free_desc(vq, head);

	vq->used_idx++;

	spinlock_release(&vq->lock);

	return token;
}

bool virtq_has_buf(struct virtq *vq)
{
	dma_rmb();
	return vq->used_idx != vq->used->idx;
}

void virtq_kick(struct virtq *vq)
{
	__asm__ __volatile__("fence iorw, iorw" ::: "memory");
	mmio_write32(&vq->regs->queue_notify, vq->queue_idx);
}

u16 virtq_desc_count(struct virtq *vq)
{
	spinlock_acquire(&vq->lock);
	u16 count = vq->num - vq->num_free;
	spinlock_release(&vq->lock);
	return count;
}
