#pragma once

#include <arch/cpu.h>

/* 编译器屏障（防止编译器重排序） */
#define barrier() __asm__ __volatile__("" ::: "memory")

/* 内存屏障（全屏障） */
static inline void mb(void) { arch_mb(); }

/* 读内存屏障 */
static inline void rmb(void) { arch_rmb(); }

/* 写内存屏障 */
static inline void wmb(void) { arch_wmb(); }

/* DMA 屏障：guest CPU 与设备/QEMU 间的共享内存顺序 */
#define dma_mb()  __asm__ __volatile__("fence iorw,iorw" ::: "memory")
#define dma_rmb() __asm__ __volatile__("fence ir,ir"   ::: "memory")
#define dma_wmb() __asm__ __volatile__("fence ow,ow"   ::: "memory")
