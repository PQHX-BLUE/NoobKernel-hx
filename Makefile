# 工具链设置
TOOL_PREFIX = riscv64-unknown-elf-
CC = $(TOOL_PREFIX)gcc
AS = $(TOOL_PREFIX)gcc
LD = $(TOOL_PREFIX)ld
OBJCOPY = $(TOOL_PREFIX)objcopy
OBJDUMP = $(TOOL_PREFIX)objdump
GDB = gdb-multiarch
PY = python3
CP = cp
QEMU = qemu-system-riscv64

QEMU_FLAGS ?= -nographic -machine virt -m 1G -bios default -smp 1
QEMUGDB ?= -gdb tcp::1234
GDB_PORT ?= 1234

# 编译参数设置
ARCH ?= QEMU
ROOT_DIR := $(shell pwd)
SRC_DIR := $(ROOT_DIR)/src
BUILD_DIR := $(ROOT_DIR)/build/$(ARCH)
INCLUDES := $(ROOT_DIR)/include/
RULES_MK := $(ROOT_DIR)/rules.mk
MODULES := boot misc mm hal trap task sync fs syscall ipc
MODULE_DIRS := $(foreach m,$(MODULES),$(BUILD_DIR)/$(m))
MODULE_MAKEFILES := $(foreach m,$(MODULES),$(SRC_DIR)/$(m)/Makefile)
MODULE_OBJS := $(foreach d,$(MODULE_DIRS),$(d).o)
TARGET := $(BUILD_DIR)/kernel

C_FLAGS := -Wall -Werror -O -O0 -fno-omit-frame-pointer -ggdb -std=gnu11
C_FLAGS += -Wno-unused-variable -Wno-unused-function
C_FLAGS += -MMD -MP
C_FLAGS += -c
C_FLAGS += -march=rv64imafdc -mabi=lp64d
C_FLAGS += -mcmodel=medany
C_FLAGS += -ffreestanding -fno-common -nostdlib -mno-relax -nostdinc
C_FLAGS += -I $(INCLUDES)
C_FLAGS += $(shell $(CC) -fno-stack-protector -E -x c /dev/null >/dev/null 2>&1 && echo -fno-stack-protector)
C_FLAGS += -D $(ARCH)

INIT_PROC ?= autoinit
ifeq ($(INIT_PROC), testrunner)
C_FLAGS += -D COMPETITION
USER_PROG := testrunner
else ifeq ($(INIT_PROC), autoinit)
C_FLAGS += -D COMPETITION
USER_PROG := autoinit
else ifeq ($(INIT_PROC), dyntest)
C_FLAGS += -D COMPETITION
USER_PROG := dyntest
else ifeq ($(INIT_PROC), mmaptest)
C_FLAGS += -D COMPETITION
USER_PROG := mmaptest
else
USER_PROG := shell
endif

# Disable PIE when possible
ifneq ($(shell $(CC) -dumpspecs 2>/dev/null | grep -e '[^f]no-pie'),)
C_FLAGS += -fno-pie -no-pie
endif

AS_FLAGS := $(C_FLAGS)

LD_FLAGS := -z max-page-size=4096
LD_FLAGS += -T $(ROOT_DIR)/scripts/kernel.ld

#辅助函数
log = @printf '  %-10s %s\n' '$1' '$(patsubst $(SRC_DIR)/%,%,$(patsubst $(BUILD_DIR)/%,%,$2))'

# 用户程序设置
USER_DIR := $(ROOT_DIR)/user
USER_BUILD_DIR := $(BUILD_DIR)/user
USER_CFLAGS := -ffreestanding -nostdlib -nostartfiles -mno-relax
USER_CFLAGS += -Wall -Werror -O2 -g
USER_CFLAGS += -mcmodel=medany
USER_CFLAGS += -fno-omit-frame-pointer
USER_CFLAGS += -I $(USER_DIR)
USER_CFLAGS += $(shell $(CC) -fno-stack-protector -E -x c /dev/null >/dev/null 2>&1 && echo -fno-stack-protector)

EMBEDDED_SHELL := $(BUILD_DIR)/shell_embed.o

.PHONY: all clean run debug vs-debug docs

all: kernel-rv

kernel-rv: $(BUILD_DIR)/kernel
	@cp $< $@

$(USER_BUILD_DIR)/$(USER_PROG).o: $(USER_DIR)/$(USER_PROG).c | $(USER_BUILD_DIR)
	$(call log,CC (user),$<)
	@$(CC) $(USER_CFLAGS) -c -o $@ $<

$(USER_BUILD_DIR)/$(USER_PROG): $(USER_BUILD_DIR)/$(USER_PROG).o
	$(call log,LD (user),$@)
	@$(LD) -T $(USER_DIR)/linker.ld -o $@ $^

$(EMBEDDED_SHELL): $(USER_BUILD_DIR)/$(USER_PROG)
	$(call log,EMBED,$@)
	@cp $< $(USER_BUILD_DIR)/shell.bin
	@cd $(USER_BUILD_DIR) && $(OBJCOPY) -I binary -O elf64-littleriscv -B riscv shell.bin $@

$(USER_BUILD_DIR):
	@mkdir -p $@

$(TARGET): $(MODULE_OBJS) $(EMBEDDED_SHELL)
	$(call log,LD,$@)
	@$(LD) $^ -o $@ $(LD_FLAGS)
	$(call log,OBJDUMP,$@.asm)
	@$(OBJDUMP) -S $(TARGET) > $@.asm
	$(call log,OBJDUMP,$@.sym)
	@$(OBJDUMP) -t $(TARGET) | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $@.sym

clean:
	$(call log,RM,$(ARCH))
	@rm -rf $(BUILD_DIR) $(EMBEDDED_SHELL)

run: $(TARGET)
	$(call log,RUN,$(ARCH))
	@$(QEMU) $(QEMU_FLAGS)

debug:
	$(call log,DEBUG,$(ARCH))
	$(QEMU) $(QEMU_FLAGS) -S $(QEMUGDB) &
	@while ! nc -zv localhost $(GDB_PORT) 2>/dev/null; do sleep 0.5; done
	@echo "GDB     connecting..."
	@$(GDB)

vs-debug:
	@echo "按F5 启动vscode可视化调试"
	@$(QEMU) $(QEMU_FLAGS) -S $(QEMUGDB)

include $(MODULE_MAKEFILES)
