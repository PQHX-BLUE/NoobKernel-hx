# GDB script for NoobKernel trapframe debugging
# Usage:
#   Terminal 1: GDB=1 bash start_qemu.sh
#   Terminal 2: riscv64-unknown-elf-gdb -x scripts/gdb_watch.gdb build/QEMU/kernel
#
# The script will:
# 1. Connect to QEMU
# 2. Let the kernel boot (it halts at first instruction due to -S)
# 3. Set a breakpoint on kthread_exit (called right after TRAPFRAME is printed)
# 4. When breakpoint hits the first time, read watched_tf_pa, set a hardware watchpoint
# 5. Delete the breakpoint to avoid hitting it again
# 6. Continue — the watchpoint will fire when anything writes to the trapframe

set pagination off
set confirm off

target remote :1234

# Let boot progress to where autoinit starts
# Set breakpoint on kthread_exit to read watched_tf_pa
# The first kthread_exit call will be after TRAPFRAME is already set
set $watch_set = 0

break kthread_exit
commands
  silent
  if $watch_set == 0
    set $watch_set = 1
    printf "TRAPFRAME PA = 0x%lx, setting hardware watchpoint\n", watched_tf_pa
    # Hardware watchpoint on first byte of trapframe
    watch *(char*)watched_tf_pa
    commands
      printf "\n=== TRAPFRAME WRITE DETECTED ===\n"
      printf "Address written: 0x%lx\n", watched_tf_pa
      backtrace
      printf "Continue...\n"
      continue
    end
    # Don't delete the kthread_exit breakpoint — we hit it again
    # but $watch_set prevents re-setting the watchpoint
  end
  continue
end

printf "Kernel running — waiting for first kthread_exit...\n"
continue
