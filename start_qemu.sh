#!/bin/bash
# QEMU startup script for NoobKernel
# Usage: ./start_qemu.sh [timeout_seconds]
#        GDB=1 ./start_qemu.sh    # enable GDB stub on port 1234

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
KERNEL="${ROOT_DIR}/build/QEMU/kernel"
TIMEOUT="${1:-0}"
GDB="${GDB:-0}"

if [ ! -f "$KERNEL" ]; then
    echo "Error: kernel not found at $KERNEL"
    echo "Run 'make' first to build the kernel."
    exit 1
fi

QEMU_CMD="qemu-system-riscv64 \
    -nographic \
    -machine virt \
    -m 1G \
    -smp 1 \
    -kernel ${KERNEL} \
    -bios default \
    -no-reboot \
    -drive file=sdcard-rv.img,if=none,format=raw,id=x0 \
    -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0 \
    -device virtio-net-device,netdev=net \
    -netdev user,id=net \
    -rtc base=utc"

# Note: removed -global virtio-mmio.force-legacy=false to match
#       the Docker evaluation environment (os-contest:20260510)

if [ "$GDB" = "1" ]; then
    QEMU_CMD="$QEMU_CMD -s -S"
    echo "GDB stub listening on :1234 (CPU halted at start)"
    echo "Attach: riscv64-unknown-elf-gdb build/QEMU/kernel -ex 'target remote :1234'"
fi

if [ "$TIMEOUT" -gt 0 ]; then
    exec timeout "$TIMEOUT" $QEMU_CMD
else
    exec $QEMU_CMD
fi
