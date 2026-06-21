# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## 安全规则（最高优先级）

**所有删除性和不可撤销的命令必须经过用户同意后方可执行。** 执行前必须明确告知：
1. 该命令会修改/删除哪些文件
2. 不可逆操作的后果
3. 是否有更安全的替代方案

禁止不经用户确认执行：`rm -rf`、`git reset --hard`、`git clean`、`git stash drop`、`git push --force`、`make clean`（在环境不确定时）、写入或覆盖用户未明确要求的文件。

---

## 构建与运行

### 编译
```bash
make                    # 构建内核 → kernel-rv（默认 INIT_PROC=autoinit）
make INIT_PROC=shell    # 构建交互式 Shell 版本
make clean && make -j$(nproc)  # 全量重建
```

### 运行（需要 sdcard-rv.img 和 QEMU 脚本）
```bash
# 标准方式（需要 start_qemu.sh 和 sdcard-rv.img）
./start_qemu.sh                 # 无限运行
./start_qemu.sh 120             # 120 秒超时
GDB=1 ./start_qemu.sh           # 启用 GDB stub（端口 1234）

# 备选：直接调用 QEMU
qemu-system-riscv64 -nographic -machine virt -m 1G -smp 1 \
  -bios default -no-reboot \
  -kernel build/QEMU/kernel \
  -drive file=sdcard-rv.img,if=none,format=raw,id=x0 \
  -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0
```

**注意：** `start_qemu.sh`、`build_and_run.sh`、`sdcard-rv.img`、`user/` 目录在 2026-06-18 被误删，需要重建。`sdcard-rv.img` 是一个 4GB ext4 镜像，包含 musl/glibc 测试二进制。

### 工具链
- 编译器：`riscv64-unknown-elf-gcc` (GCC 10.2.0)
- 模拟器：`qemu-system-riscv64`（QEMU 6.x+）
- 固件：OpenSBI (QEMU `-bios default`)
- GDB：`gdb-multiarch` 或 `riscv64-unknown-elf-gdb`
- 架构：`-march=rv64imafdc -mabi=lp64d`（RISC-V 64-bit）

---

## 架构概览

### 模块组织（`MODULES := boot misc mm hal trap task sync fs syscall ipc`）

- **boot** — 内核入口（`entry.S` → `main.c`），BSS 清零，子系统初始化顺序：`pm_init → plic_init → trap_init → uart_init → kvminit → init_runq → blk_init → bcache_init → virtio_init → vfs_init → ext4_init → timer_init → init_user_process → sched_enabled=true`
- **mm** — 物理内存（buddy + slab + kalloc）、虚拟内存（Sv39 页表 + VMA + COW + 缺页处理）、page cache、buffer cache
- **hal** — 硬件抽象：PLIC 中断控制器、virtio-mmio 块设备、UART、RISC-V SBI timer
- **trap** — 内核/用户陷阱处理，信号递送（`check_and_deliver_signal`），syscall 分发
- **task** — 进程管理（alloc/free/reparent）、调度（FIFO runqueue + `sched_yield`/`sleep`/`wakeup`）、内核线程、上下文切换（`switch.S`）、信号递送核心（`signal.c`）
- **sync** — 自旋锁（`intr_off` + `__atomic_exchange_n`）
- **fs** — VFS（inode/dentry/file/super）、ext4（只读完善、写入桩）、ramfs、namei 路径解析、文件描述符表
- **syscall** — Linux 兼容 syscall（~50 个），clone/execve/wait4/exit、mmap/munmap/brk、pipe、futex、nanosleep、signal
- **ipc** — pipe 环形缓冲区（含 O_NONBLOCK）、信号定义

### 关键设计决策

- **单 HART**（`-smp 1`），锁为 SMP 预留（`intr_off`/`intr_on` 嵌套计数）
- **直接映射内核** — 内核使用恒等映射，无 vmalloc/highmem
- **Sv39 三级页表** — 自定义 `PTE_M`（mapped）标志区分有效映射
- **FIFO 调度** — 无优先级/CFS，timer 中断（100Hz）设 `need_resched`
- **COW Fork** — `uvmcopy` 共享只读页 + `page->refs` 计数，`do_page_fault` 处理 COW 缺页
- **Demand Paging** — mmap/brk 只创建 VMA，缺页时分配物理页
- **Buffer Cache** — 512 个 buffer 的 LRU 块缓存，与 page cache 并存
- **Page Cache** — `include/mm/pagecache.h`，`file_read`/`file_write` 走缓存，支持文件映射 mmap
- **LOG_LEVEL=3** — `errorf`、`warnf`、`infof` 启用，`debugf`/`tracef` 禁用

### 内存布局
```
SBI:     0x80000000 - 0x80200000
KERNEL:  0x80200000 - 0x8068A000
EARLY:   0x8068B000 - 0x80693000 (8 pages)
BUDDY:   0x80800000 - 0xC0000000 (1016 MB)
USER:    0x00000000 - 0x80000000 (user space)
```

### 用户态 syscall 机制
- `ecall` → `usertrap()` → `syscall_dispatch()` → 写 `tf->a0` 返回值
- 参数提取：`arg_int(n)` / `arg_ptr(n)` / `arg_raw(n)`，直接从 `trapframe[14+n]` 读取
- 跨空间拷贝：`copyin` / `copyout` / `copyinstr`

---

## 当前状态（2026-06-21）

### 已完成的 Phase 1（19 commits, 5d87841..29bd890）
进程管理+IPC 完善：僵尸回收、孤儿重挂、pipe 死锁修复、sleep 竞态修复、信号递送、COW fork、clone 线程支持、exit_group、futex、缺页处理（详见 `phase1.md`）

### 已完成的 Phase 2（12 commits, 29bd890..4814f7d）
内存管理完善：demand paging、page cache、mprotect/madvise、TLB flush、页表回收、ASLR、内核栈 guard。其中 slab shrinker 已被 revert（递归锁 bug）

### 已知问题
1. **getcwd 测试 panic** — `user illegal instruction at 0x700115A4`，usertrap 的 IllegalInstruction case 直接 panic 而非递送 SIGILL
2. **yield 测试 COW 性能退化** — COW fork 后首次写页大量缺页，yield 测试变慢
3. **前 8/29 测试通过** — brk 到 uname 稳定，getcwd 起触发 panic
4. **`user/`、`start_qemu.sh`、`sdcard-rv.img` 缺失** — 2026-06-18 stash 事故丢失，需重建
5. **`user/autoinit.c` 的 execve 变体** — 测试 execve_abs/execve_args/execve_envp 需要在要重建的 autoinit 中支持

---

## 常用调试技巧

### 查看完整测试输出
```bash
./start_qemu.sh 120 2>&1 | tee output.md
grep -E "PANIC|Done|FAIL|OK" output.md
```

### GDB 调试
```bash
# 终端 1: 启动 QEMU（CPU 暂停在第一条指令）
GDB=1 ./start_qemu.sh

# 终端 2: 连接 GDB
riscv64-unknown-elf-gdb build/QEMU/kernel \
  -ex 'target remote :1234' \
  -ex 'break kerneltrap' \
  -ex 'continue'
```

### 添加临时诊断日志
使用 `warnf()` 宏（LOG_LEVEL=3 下可见），格式：
```c
warnf("function_name: key_var=%p detail=%d", ptr, val);
```

### Git 历史参考
- Phase 1 基 commit: `5d87841` (MIT License)
- Phase 1 终点: `29bd890` (set_tid_address)
- Phase 2 终点: `4814f7d` (slab shrinker reverted)
- 完整范围: `5d87841..HEAD`（31 commits）
