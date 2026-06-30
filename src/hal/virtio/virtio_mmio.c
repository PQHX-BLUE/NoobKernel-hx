#include "device.h"
#include <misc/log.h>
#include <sync/barrier.h>
#include <hal/plic.h>
#include <hal/riscv.h>
#include <mm/vm.h>
#include <config.h>

#define VIRTIO_MMIO_MAGIC 0x74726976
#define VIRTIO_MMIO_VERSION 1

#define VIRTIO_REG_MAGIC_VALUE 0x000
#define VIRTIO_REG_VERSION 0x004
#define VIRTIO_REG_DEVICE_ID 0x008
#define VIRTIO_REG_VENDOR_ID 0x00c
#define VIRTIO_REG_DEVICE_FEATURES 0x010
#define VIRTIO_REG_DRIVER_FEATURES 0x020
#define VIRTIO_REG_QUEUE_SEL 0x030
#define VIRTIO_REG_QUEUE_NUM_MAX 0x034
#define VIRTIO_REG_QUEUE_NUM 0x038
#define VIRTIO_REG_QUEUE_READY 0x044
#define VIRTIO_REG_QUEUE_NOTIFY 0x050
#define VIRTIO_REG_INT_STATUS 0x060
#define VIRTIO_REG_INT_ACK 0x064
#define VIRTIO_REG_STATUS 0x070
#define VIRTIO_REG_QUEUE_DESC_LO 0x080
#define VIRTIO_REG_QUEUE_DESC_HI 0x084
#define VIRTIO_REG_QUEUE_AVAIL_LO 0x090
#define VIRTIO_REG_QUEUE_AVAIL_HI 0x094
#define VIRTIO_REG_QUEUE_USED_LO 0x0a0
#define VIRTIO_REG_QUEUE_USED_HI 0x0a4
#define VIRTIO_REG_CONFIG_GEN 0x0fc
#define VIRTIO_REG_CONFIG 0x100

static inline u32 virtio_read_reg(struct virtio_device *dev, u32 offset)
{
	return mmio_read32((void *)((uintptr_t)dev->regs + offset));
}

static inline void virtio_write_reg(struct virtio_device *dev, u32 offset,
				    u32 val)
{
	mmio_write32((void *)((uintptr_t)dev->regs + offset), val);
}

void virtio_set_status(struct virtio_device *dev, u32 status)
{
	virtio_write_reg(dev, VIRTIO_REG_STATUS, status);
	mb();
}

u32 virtio_get_status(struct virtio_device *dev)
{
	rmb();
	return virtio_read_reg(dev, VIRTIO_REG_STATUS);
}

int virtio_mmio_probe(struct virtio_mmio_regs *regs, u32 irqno)
{
	u32 magic = mmio_read32(&regs->magic_value);
	u32 version = mmio_read32(&regs->version);
	u32 device_id = mmio_read32(&regs->device_id);
	u32 vendor_id = mmio_read32(&regs->vendor_id);

	if (magic != VIRTIO_MMIO_MAGIC) {
		warnf("virtio_mmio: invalid magic %x", magic);
		return -1;
	}

	if (version != 1 && version != 2) {
		warnf("virtio_mmio: unsupported version %d", version);
		return -1;
	}

	if (device_id == 0) {
		debugf("virtio_mmio: no device at this address");
		return -1;
	}

	infof("virtio_mmio: found device id=%d, vendor=%x", device_id,
	      vendor_id);
	return 0;
}

int virtio_mmio_init(struct virtio_device *dev)
{
	virtio_set_status(dev, 0);
	mb();

	virtio_set_status(dev, VIRTIO_CONFIG_S_ACKNOWLEDGE);
	if (!(virtio_get_status(dev) & VIRTIO_CONFIG_S_ACKNOWLEDGE)) {
		errorf("virtio_mmio_init: ACKNOWLEDGE failed");
		return -1;
	}

	virtio_set_status(dev,
			  VIRTIO_CONFIG_S_ACKNOWLEDGE | VIRTIO_CONFIG_S_DRIVER);
	if (!(virtio_get_status(dev) & VIRTIO_CONFIG_S_DRIVER)) {
		errorf("virtio_mmio_init: DRIVER failed");
		return -1;
	}

	dev->device_id = virtio_read_reg(dev, VIRTIO_REG_DEVICE_ID);
	dev->vendor_id = virtio_read_reg(dev, VIRTIO_REG_VENDOR_ID);
	dev->version = virtio_read_reg(dev, VIRTIO_REG_VERSION);

	infof("virtio_mmio_init: device initialized, id=%d version=%u",
	      dev->device_id, dev->version);
	return 0;
}

int virtio_negotiate_features(struct virtio_device *dev, u64 required,
			      u64 rejected)
{
	u64 device_features = 0;

	/* read bank 0 (bits 0-31) */
	mmio_write32(&dev->regs->device_features_sel, 0);
	u32 dev_feat_lo = mmio_read32(&dev->regs->device_features);
	device_features = dev_feat_lo;

	/* read bank 1 (bits 32-63). On transitional devices,
	 * bank selection works even with version==1. */
	mmio_write32(&dev->regs->device_features_sel, 1);
	u32 dev_feat_hi = mmio_read32(&dev->regs->device_features);
	device_features |= (u64)dev_feat_hi << 32;

	infof("virtio: device features lo=0x%08x hi=0x%08x (full=0x%016llx)",
	      dev_feat_lo, dev_feat_hi, device_features);

	/* driver supports: device features minus rejected, plus required */
	u64 driver_features = (device_features & ~rejected) | required;

	infof("virtio: driver features = 0x%016llx", driver_features);

	/* write bank 0 (bits 0-31) */
	mmio_write32(&dev->regs->driver_features_sel, 0);
	mmio_write32(&dev->regs->driver_features,
		     (u32)(driver_features & 0xffffffff));

	/* write bank 1 (bits 32-63) unconditionally. If the device
	 * doesn't support bank selection, the sel write is ignored
	 * and this just overwrites bank 0 with the upper bits —
	 * harmless since upper bits are 0 for legacy-only devices. */
	mmio_write32(&dev->regs->driver_features_sel, 1);
	mmio_write32(&dev->regs->driver_features,
		     (u32)(driver_features >> 32));

	dev->negotiated_features = driver_features;

	/* barrier: ensure driver features are visible before FEATURES_OK */
	mb();

	/* append FEATURES_OK to status and verify */
	u32 status = mmio_read32(&dev->regs->status);
	mmio_write32(&dev->regs->status, status | VIRTIO_CONFIG_S_FEATURES_OK);
	mb();

	status = mmio_read32(&dev->regs->status);
	if (!(status & VIRTIO_CONFIG_S_FEATURES_OK)) {
		errorf("virtio: FEATURES_OK rejected (status=0x%x)", status);
		errorf("virtio: device_features=0x%016llx driver_features=0x%016llx",
		       device_features, driver_features);
		mmio_write32(&dev->regs->status, VIRTIO_CONFIG_S_FAILED);
		return -1;
	}

	infof("virtio: features negotiated OK (status=0x%x)", status);
	return 0;
}

int virtio_setup_vq(struct virtio_device *dev, u32 vq_idx, u16 num,
		    void *ext_mem)
{
	if (vq_idx >= 8) {
		errorf("virtio_setup_vq: invalid vq_idx %d", vq_idx);
		return -1;
	}

	virtio_write_reg(dev, VIRTIO_REG_QUEUE_SEL, vq_idx);
	mb();

	u32 max = virtio_read_reg(dev, VIRTIO_REG_QUEUE_NUM_MAX);
	if (num > max) {
		warnf("virtio_setup_vq: requested %d > max %d, using max", num,
		      max);
		num = max;
	}

	if (num == 0) {
		errorf("virtio_setup_vq: queue %d not available", vq_idx);
		return -1;
	}

	struct virtq *vq = virtq_create(dev->regs, vq_idx, num, ext_mem);
	if (!vq) {
		errorf("virtio_setup_vq: failed to create virtq");
		return -1;
	}

	virtio_write_reg(dev, VIRTIO_REG_QUEUE_NUM, num);
	mb();

	uintptr_t desc_pa = va2pa(kpagetable, (uintptr_t)vq->descs);
	uintptr_t avail_pa = va2pa(kpagetable, (uintptr_t)vq->avail);
	uintptr_t used_pa = va2pa(kpagetable, (uintptr_t)vq->used);

	if (dev->negotiated_features & VIRTIO_F_VERSION_1) {
		/* Modern (virtio 1.0): separate 64-bit addresses */
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_DESC_LO,
				 (u32)(desc_pa & 0xffffffff));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_DESC_HI,
				 (u32)(desc_pa >> 32));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_AVAIL_LO,
				 (u32)(avail_pa & 0xffffffff));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_AVAIL_HI,
				 (u32)(avail_pa >> 32));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_USED_LO,
				 (u32)(used_pa & 0xffffffff));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_USED_HI,
				 (u32)(used_pa >> 32));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_READY, 1);
		mb();
	} else {
		/* Legacy mode: GuestPageSize(0x028) + QueueAlign(0x03c)
		 * + QueuePFN(0x040). GuestPageSize is critical for QEMU
		 * to correctly compute vring offsets from QueuePFN. */
		virtio_write_reg(dev, 0x028, PAGE_SIZE);
		mb();
		virtio_write_reg(dev, 0x03c, VRING_ALIGN);
		mb();
		virtio_write_reg(dev, 0x040, (u32)(desc_pa >> 12));
		mb();
		virtio_write_reg(dev, VIRTIO_REG_QUEUE_READY, 1);
		mb();
		infof("virtio_setup_vq: legacy pgsz=%x align=%x PFN=%x",
		      PAGE_SIZE, VRING_ALIGN, (u32)(desc_pa >> 12));
	}

	dev->vqs[vq_idx] = vq;
	dev->num_vqs++;

	infof("virtio_setup_vq: vq %d ready, num=%d, desc_pa=0x%llx avail_pa=0x%llx used_pa=0x%llx",
	      vq_idx, num, (u64)desc_pa, (u64)avail_pa, (u64)used_pa);
	return 0;
}

void virtio_irq_handler(struct virtio_device *dev)
{
	u32 status = virtio_read_reg(dev, VIRTIO_REG_INT_STATUS);

	if (status & 1) {
		debugf("virtio_irq: used buffer notification");
	}

	if (status & 2) {
		debugf("virtio_irq: configuration change");
	}

	virtio_write_reg(dev, VIRTIO_REG_INT_ACK, status);
	mb();
}

u32 virtio_read_config(struct virtio_device *dev, u32 offset)
{
	u32 old_gen, new_gen;
	u32 value;

	do {
		old_gen = virtio_read_reg(dev, VIRTIO_REG_CONFIG_GEN);
		value = virtio_read_reg(dev, VIRTIO_REG_CONFIG + offset);
		new_gen = virtio_read_reg(dev, VIRTIO_REG_CONFIG_GEN);
	} while (old_gen != new_gen);

	return value;
}

void virtio_write_config(struct virtio_device *dev, u32 offset, u32 value)
{
	virtio_write_reg(dev, VIRTIO_REG_CONFIG + offset, value);
	mb();
}
