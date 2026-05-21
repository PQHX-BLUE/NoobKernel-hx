#pragma once

#define CPU_NUM 1

#define CACHE_LINE_SIZE 64

#define TIMEBASE_FREQ 100000000UL
#define MEM_SIZE (128 * 1024 * 1024)
#define PM_START 0x80000000ULL

#ifndef __ASSEMBLY__

#define PLIC {.addr = 0, .len = 0}

#define VIRTIO_MMIO_0 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_1 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_2 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_3 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_4 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_5 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_6 {.addr = 0, .len = 0, .irqno = 0}
#define VIRTIO_MMIO_7 {.addr = 0, .len = 0, .irqno = 0}

#define UART_0 {.addr = 0, .len = 0, .irqno = 0}

#endif
