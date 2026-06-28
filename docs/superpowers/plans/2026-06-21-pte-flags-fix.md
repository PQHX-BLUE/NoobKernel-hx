# PTE_Dirty 位 / PTE_M 标志冲突修复实现计划

> **供代理工作者使用：** 必需的子技能：使用 superpowers:subagent-driven-development（推荐）或 superpowers:executing-plans 来逐任务实现此计划。步骤使用复选框 (`- [ ]`) 语法进行跟踪。

**目标：** 修复 PTE 标志位管理中的两个相关问题：(1) mappages 从不设置必需的 PTE_A/PTE_D 硬件位，(2) PTE_FLAGS 将硬件位与 RSW（保留给监管模式的软件）位不加区分地混合在一起。

**架构：** PTE_M 保持在 bit 8（合法的 RSW——在 RISC-V 规范中保留给监管模式软件的位）。修复仅减少 PTE_FLAGS 的掩码值，只捕获硬件位（0xFF），并在部分调用点显式处理 PTE_M 设置。不会改变行为——纯粹是正确性方面的改进。

**技术栈：** RISC-V 64 位，GCC 10.2.0，QEMU virt 机器

## 全局约束

- 所有 70 个基础测试必须继续通过
- 单 HART 内核
- 变更最小化——无重构，无新增功能
- 构建：`make -j$(nproc)`；运行：`./start_qemu.sh 120`

---

## 问题分析

### RISC-V Sv39 PTE 位布局

| 位 | 名称 | 含义 | 谁管理 |
|----|------|-----------|----------|
| 0 | V | 有效 | 软件 |
| 1 | R | 可读 | 软件 |
| 2 | W | 可写 | 软件 |
| 3 | X | 可执行 | 软件 |
| 4 | U | 用户 | 软件 |
| 5 | G | 全局 | 软件 |
| 6 | A | 已访问 | **硬件**（在真实硅片上） |
| 7 | D | 脏 | **硬件**（在真实硅片上） |
| 8-9 | RSW | 保留给监管模式软件 | **软件**（自定义，不会被硬件触碰） |
| 10-53 | PPN | 物理页号 | 两者共同 |
| 54-63 | 保留 | 保留 | 两者都不触碰 |

### 实际的 Bug

**Bug A：从未设置 PTE_A/PTE_D。** `mappages` 调用 `perm &= 0x3f`，仅保留 V/R/W/X/U/G（位 0-5）。位 6-7（A、D）从未设置。在 QEMU 上，MMU 会忽略缺失的 A/D 位，所以一切正常。但在遵循标准的真实硬件上，MMU 会对 A=0 的访问触发页面异常。每个映射都缺少必需的 `PTE_A | PTE_D`。

**Bug B：PTE_FLAGS = 0x3FF 混合了硬件位和 RSW 位。** `0x3FF` 保留位 0-9。这意味着当 `vm.c:117` 执行 `PTE_FLAGS(*pte) | PTE_W | PTE_M` 时，可能在新的 COW PTE 中残留原始页面中被硬件设置的脏位。在 COW 中断期间，我们应当仅传播硬件权限位（0xFF），而不是 RSW 位（0x300）。

### 什么保持不变

- `PTE_M = (1L << 8)` — 位于 RSW 位，符合规范。**不变。**
- `mappages` 中的 `perm &= 0x3f` — 用于操作权限。**不变。**（A/D 分别添加）

---

## 要修改的文件

| 文件 | 角色 | 变更内容 |
|------|------|----------|
| `include/mm/pagetable.h` | 修复 PTE_FLAGS 掩码，添加 PTE_RSW 定义 | 改 1 行 |
| `include/arch/riscv64/mmu.h` | 镜像相同的修复 | 改 1 行 |
| `include/arch/loongarch64/mmu.h` | 镜像相同的修复 | 改 1 行 |
| `src/syscall/proc.c` | 在 fork COW 传播中显式处理 PTE_M | 改 2 行 |
| `src/mm/vm.c` | 在 COW 断点 PTE 重建中处理剥离问题 | 改 2 行 |

---

### 任务 1：收紧 PTE_FLAGS 至仅硬件位

**文件：** `include/mm/pagetable.h:23`、`include/arch/riscv64/mmu.h:21`、`include/arch/loongarch64/mmu.h:15`

**说明：** `PTE_FLAGS(pte)` 将 10 个低位全部保留（`0x3FF`），包括 RSW 位 8-9。将其减少为仅保留硬件位（`0xFF`），并添加明确的 PTE_RSW 掩码。当代码需要同时提取硬件权限和 RSW 位时，显式添加 `(pte & PTE_RSW)`。

- [ ] **步骤 1：更新 include/mm/pagetable.h**

```c
- #define PTE_FLAGS(pte) ((pte) & 0x3FF)
+ #define PTE_HW_FLAGS(pte) ((pte) & 0xFF)      /* hardware-managed bits V/R/W/X/U/G/A/D */
+ #define PTE_RSW_MASK     0x300UL               /* bits 8-9: reserved for supervisor software */
+ #define PTE_FLAGS(pte)    ((pte) & 0x3FF)      /* kept for backward compat — prefer PTE_HW_FLAGS */
```

- [ ] **步骤 2：更新 include/arch/riscv64/mmu.h（第 21 行）**

应用相同的 `PTE_HW_FLAGS` 和 `PTE_RSW_MASK` 追加内容。

- [ ] **步骤 3：更新 include/arch/loongarch64/mmu.h（第 15 行）**

应用相同的追加内容。

- [ ] **步骤 4：构建内核**

```bash
cd /home/pqhx/OS_Com/NoobKernel-self && make -j$(nproc)
```

预期：构建成功。

- [ ] **步骤 5：提交**

```bash
git add include/mm/pagetable.h include/arch/riscv64/mmu.h include/arch/loongarch64/mmu.h
git commit -m "fix(mmu): tighten PTE_FLAGS to hardware bits only, add PTE_HW_FLAGS"
```

此任务不改变运行时行为——仅在头文件中新增定义。所有现有代码继续使用具有相同行为的 `PTE_FLAGS`。

---

### 任务 2：在 mappages 中设置必需的 PTE_A/PTE_D 位

**文件：** `src/mm/pagetable.c:107-115`

**说明：** 硬件要求为每次页表项访问设置 PTE_A（已访问）和 PTE_D（脏）。QEMU 不强制执行，但真实硅片会触发异常。在 `mappages` 中，始终与软件设置的 `perm` 位一起设置这两个标志。

- [ ] **步骤 1：修改 mappages 以包含 A/D 位**

在 `src/mm/pagetable.c` 中，将第 107-115 行替换为：

```c
	perm &= 0x3f;
+	int pte_flags = perm | PTE_A | PTE_D;   /* A/D required for real hardware */
	for (size_t i = 0; i < npages; i++) {
		pte = va2pte(pagetable, va + i * PAGE_SIZE, true);
		if (!pte)
			return -ENOMEM;
		if (*pte & PTE_M) {
			return -EADDRINUSE;
		}
-		*pte = PA2PTE(pa + i * PAGE_SIZE) | perm | PTE_M;
+		*pte = PA2PTE(pa + i * PAGE_SIZE) | pte_flags | PTE_M;
	}
```

- [ ] **步骤 2：构建内核**

```bash
make -j$(nproc)
```

预期：构建成功。

- [ ] **步骤 3：运行完整测试套件**

```bash
./start_qemu.sh 120 2>&1 | tee output.md
grep -E "PANIC|Done|FAIL" output.md
```

预期：`=== Done ===`，70/70 通过。

- [ ] **步骤 4：提交**

```bash
git add src/mm/pagetable.c
git commit -m "fix(mmu): set PTE_A and PTE_D in mappages for real hardware compliance"
```

---

### 任务 3：修复 fork COW 传播中的 PTE 重建问题

**文件：** `src/syscall/proc.c:60-79`

**说明：** fork 的 `uvmcopy` 执行：

```c
int perm = PTE_FLAGS(*pte) & ~PTE_M;   // 提取并去除 PTE_M
...
mappages(..., perm | PTE_M | PTE_V);    // 重新添加 PTE_M
```

现在 `PTE_FLAGS` 保留 RSW 位，`perm` 可能带有杂散位。显式使用 `PTE_HW_FLAGS` 并显式分离 PTE_RSW。

- [ ] **步骤 1：修复 fork COW PTE 重建**

在 `src/syscall/proc.c` 第 64 行，替换为：

```c
-	int perm = PTE_FLAGS(*pte) & ~PTE_M;
+	int perm = PTE_HW_FLAGS(*pte);
```

在第 79 行，替换为：

```c
-	if (mappages(new, va, pa, 1, perm | PTE_M | PTE_V)) {
+	if (mappages(new, va, pa, 1, perm | PTE_M | PTE_V | PTE_A | PTE_D)) {
```

**说明：** `perm` 现仅包含硬件位（V/R/W/X/U/G/A/D）。在调用 `mappages`（内部会自动添加 `PTE_A | PTE_D`，但显式设置以确保安全性）之前，显式重新添加 `PTE_M` 和 V 标志。

- [ ] **步骤 2：构建内核**

```bash
make -j$(nproc)
```

预期：构建成功。

- [ ] **步骤 3：运行完整测试套件**

```bash
./start_qemu.sh 120 2>&1 | tee output.md
```

预期：`=== Done ===`，70/70 通过。fork、clone、execve 测试必须通过。

- [ ] **步骤 4：提交**

```bash
git add src/syscall/proc.c
git commit -m "fix(fork): use PTE_HW_FLAGS for COW permission propagation"
```

---

### 任务 4：修复 vm.c COW 断点中的 PTE 重建问题

**文件：** `src/mm/vm.c:117`

**说明：** 在 COW 断点期间，慢速路径会重建 PTE：

```c
*pte = PA2PTE((uintptr_t)new_page) | (PTE_FLAGS(*pte) | PTE_W | PTE_M);
```

`PTE_FLAGS(*pte)` 获取位 0-9，然后我们与 `PTE_W` 进行按位或（已经在位 2 中，所以重复了）和 `PTE_M`（已经在位 8 中，所以重复了）。但实际的 bug 是：来自共享页的**脏位**可能被置位（若在 COW 中断前写入过），我们要在新的私有页中清除它，以便后续写入时硬件能够正确追踪脏状态。使用 `PTE_HW_FLAGS`，它去除了 RSW 位（包括 `PTE_M`），并显式重新应用 `PTE_M | PTE_A | PTE_D`。

- [ ] **步骤 1：修复 COW 中断 PTE 重建**

在 `src/mm/vm.c` 第 115-118 行，替换为：

```c
-		pg->refs--;
-		*pte = PA2PTE((uintptr_t)new_page)
-		      | (PTE_FLAGS(*pte) | PTE_W | PTE_M);
+		pg->refs--;
+		*pte = PA2PTE((uintptr_t)new_page)
+		      | (PTE_HW_FLAGS(*pte) | PTE_W | PTE_M | PTE_A | PTE_D);
```

**说明：** `PTE_HW_FLAGS` 从旧共享 PTE 中剥离出 RSW 位，我们显式重新应用 `PTE_M` 和 `PTE_A | PTE_D`。`PTE_W` 权限位按预期添加。

- [ ] **步骤 2：构建内核**

```bash
make -j$(nproc)
```

预期：构建成功。

- [ ] **步骤 3：运行完整测试套件**

```bash
./start_qemu.sh 120 2>&1 | tee output.md
```

预期：`=== Done ===`，70/70 通过。

- [ ] **步骤 4：提交**

```bash
git add src/mm/vm.c
git commit -m "fix(cow): use PTE_HW_FLAGS and set A/D bits in COW break PTE rebuild"
```

---

## 验证

所有修复完成后，运行完整套件：

```bash
cd /home/pqhx/OS_Com/NoobKernel-self
make clean && make -j$(nproc)
./start_qemu.sh 120 2>&1 | tee output.md
grep -E "PANIC|Done|FAIL|OK" output.md
```

**预期输出：**
- 无 `PANIC` 行
- 无 `FAIL` 行
- `=== Done ===`
- 70/70 通过（35 musl + 35 glibc）
